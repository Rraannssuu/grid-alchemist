#include "db/DatabaseManager.hpp"
#include "core/Hash.hpp"
#include <mysql.h>
#include <cstdlib>
#include <cstring>

namespace ga {

namespace {

Suit parseSuit(const char* s) {
    if (!s) return Suit::SPADES;
    std::string str(s);
    if (str == "HEARTS")   return Suit::HEARTS;
    if (str == "DIAMONDS") return Suit::DIAMONDS;
    if (str == "CLUBS")    return Suit::CLUBS;
    return Suit::SPADES;
}

// RAII ACID Transaction Guard
class TxGuard {
public:
    explicit TxGuard(MYSQL* conn, std::string& err) : conn_(conn), err_(err) {
        if (mysql_query(conn_, "START TRANSACTION") != 0) {
            err_ = mysql_error(conn_);
            active_ = false;
        } else {
            active_ = true;
        }
    }
    ~TxGuard() {
        if (active_ && !committed_) {
            mysql_query(conn_, "ROLLBACK");
        }
    }
    bool ok() const { return active_; }
    bool commit() {
        if (!active_) return false;
        if (mysql_query(conn_, "COMMIT") != 0) {
            err_ = mysql_error(conn_);
            return false;
        }
        committed_ = true;
        return true;
    }

private:
    MYSQL* conn_;
    std::string& err_;
    bool active_ = false;
    bool committed_ = false;
};

struct StmtGuard {
    MYSQL_STMT* stmt = nullptr;
    explicit StmtGuard(MYSQL* conn) : stmt(mysql_stmt_init(conn)) {}
    ~StmtGuard() {
        if (stmt) mysql_stmt_close(stmt);
    }
    operator MYSQL_STMT*() const { return stmt; }
};

bool execSimpleUpdate(MYSQL* conn, const char* sql,
                      MYSQL_BIND* binds, std::string& outError) {
    StmtGuard stmt(conn);
    if (!stmt) {
        outError = mysql_error(conn);
        return false;
    }
    if (mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0) {
        outError = mysql_stmt_error(stmt);
        return false;
    }
    if (binds && mysql_stmt_bind_param(stmt, binds) != 0) {
        outError = mysql_stmt_error(stmt);
        return false;
    }
    if (mysql_stmt_execute(stmt) != 0) {
        outError = mysql_stmt_error(stmt);
        return false;
    }
    return true;
}

bool deductGoldInTx(MYSQL* conn, int runId, int cost, std::string& outError) {
    const char* sql =
        "UPDATE runs SET gold = gold - ? "
        "WHERE run_id = ? AND status IN ('ACTIVE', 'WON') AND gold >= ?";
    int c1 = cost, rId = runId, c2 = cost;
    MYSQL_BIND b[3]{};
    b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &c1;
    b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &rId;
    b[2].buffer_type = MYSQL_TYPE_LONG; b[2].buffer = &c2;

    StmtGuard stmt(conn);
    if (!stmt ||
        mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
        mysql_stmt_bind_param(stmt, b) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        outError = stmt ? mysql_stmt_error(stmt) : mysql_error(conn);
        return false;
    }
    if (mysql_stmt_affected_rows(stmt) == 0) {
        outError = "Insufficient gold or inactive run.";
        return false;
    }
    return true;
}

bool addGoldInTx(MYSQL* conn, int runId, int delta, std::string& outError) {
    const char* sql = "UPDATE runs SET gold = gold + ? WHERE run_id = ?";
    MYSQL_BIND b[2]{};
    b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &delta;
    b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &runId;
    return execSimpleUpdate(conn, sql, b, outError);
}

bool logShopTxInTx(MYSQL* conn, int runId, int roundNum,
                   const std::string& actionType, int refId, bool hasRef,
                   int goldDelta, std::string& outError) {
    const char* sql =
        "INSERT INTO shop_transactions (run_id, round_number, action_type, reference_id, gold_delta) "
        "VALUES (?, ?, ?, ?, ?)";
    unsigned long actLen = static_cast<unsigned long>(actionType.size());
    my_bool refNull = hasRef ? 0 : 1;

    MYSQL_BIND b[5]{};
    b[0].buffer_type = MYSQL_TYPE_LONG;   b[0].buffer = &runId;
    b[1].buffer_type = MYSQL_TYPE_LONG;   b[1].buffer = &roundNum;
    b[2].buffer_type = MYSQL_TYPE_STRING; b[2].buffer = const_cast<char*>(actionType.c_str());
    b[2].buffer_length = actLen;          b[2].length = &actLen;
    b[3].buffer_type = MYSQL_TYPE_LONG;   b[3].buffer = &refId;
    b[3].is_null = &refNull;
    b[4].buffer_type = MYSQL_TYPE_LONG;   b[4].buffer = &goldDelta;

    return execSimpleUpdate(conn, sql, b, outError);
}

} // namespace

struct DatabaseManager::Impl {
    MYSQL* conn = nullptr;
};

DatabaseManager::DatabaseManager() : pimpl_(std::make_unique<Impl>()) {}

DatabaseManager::~DatabaseManager() {
    if (pimpl_->conn) {
        mysql_close(pimpl_->conn);
        pimpl_->conn = nullptr;
    }
}

bool DatabaseManager::connect(const DbConfig& config, std::string& outError) {
    if (pimpl_->conn) {
        mysql_close(pimpl_->conn);
        pimpl_->conn = nullptr;
    }
    pimpl_->conn = mysql_init(nullptr);
    if (!pimpl_->conn) {
        outError = "mysql_init() failed.";
        return false;
    }
    if (!mysql_real_connect(pimpl_->conn, config.host.c_str(), config.user.c_str(),
                            config.password.c_str(), config.database.c_str(),
                            config.port, nullptr, 0)) {
        outError = mysql_error(pimpl_->conn);
        mysql_close(pimpl_->conn);
        pimpl_->conn = nullptr;
        return false;
    }
    return true;
}

bool DatabaseManager::isConnected() const {
    return pimpl_->conn != nullptr;
}

std::vector<CardCatalogEntry> DatabaseManager::loadCardsCatalog(std::string& outError) {
    std::vector<CardCatalogEntry> cards;
    if (!pimpl_->conn) { outError = "Not connected."; return cards; }

    if (mysql_query(pimpl_->conn,
            "SELECT card_id, suit, rank_name, rank_order, point_value "
            "FROM cards_catalog ORDER BY card_id ASC") != 0) {
        outError = mysql_error(pimpl_->conn);
        return cards;
    }
    MYSQL_RES* res = mysql_store_result(pimpl_->conn);
    if (!res) { outError = mysql_error(pimpl_->conn); return cards; }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(res)) != nullptr) {
        CardCatalogEntry e;
        e.cardId     = row[0] ? std::atoi(row[0]) : 0;
        e.suit       = parseSuit(row[1]);
        e.rankName   = row[2] ? row[2] : "";
        e.rankOrder  = row[3] ? std::atoi(row[3]) : 0;
        e.pointValue = row[4] ? std::atoi(row[4]) : 0;
        cards.push_back(e);
    }
    mysql_free_result(res);
    return cards;
}

std::vector<CharmCatalogEntry> DatabaseManager::loadCharmsCatalog(std::string& outError) {
    std::vector<CharmCatalogEntry> list;
    if (!pimpl_->conn) { outError = "Not connected."; return list; }

    if (mysql_query(pimpl_->conn,
            "SELECT charm_id, name, description, cost, effect_key "
            "FROM charms_catalog ORDER BY charm_id ASC") != 0) {
        outError = mysql_error(pimpl_->conn);
        return list;
    }
    MYSQL_RES* res = mysql_store_result(pimpl_->conn);
    if (!res) { outError = mysql_error(pimpl_->conn); return list; }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(res)) != nullptr) {
        CharmCatalogEntry e;
        e.charmId     = row[0] ? std::atoi(row[0]) : 0;
        e.name        = row[1] ? row[1] : "";
        e.description = row[2] ? row[2] : "";
        e.cost        = row[3] ? std::atoi(row[3]) : 0;
        e.effectKey   = row[4] ? row[4] : "";
        list.push_back(e);
    }
    mysql_free_result(res);
    return list;
}

std::vector<StampCatalogEntry> DatabaseManager::loadStampsCatalog(std::string& outError) {
    std::vector<StampCatalogEntry> list;
    if (!pimpl_->conn) { outError = "Not connected."; return list; }

    if (mysql_query(pimpl_->conn,
            "SELECT stamp_id, name, description, cost, effect_key "
            "FROM stamps_catalog ORDER BY stamp_id ASC") != 0) {
        outError = mysql_error(pimpl_->conn);
        return list;
    }
    MYSQL_RES* res = mysql_store_result(pimpl_->conn);
    if (!res) { outError = mysql_error(pimpl_->conn); return list; }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(res)) != nullptr) {
        StampCatalogEntry e;
        e.stampId     = row[0] ? std::atoi(row[0]) : 0;
        e.name        = row[1] ? row[1] : "";
        e.description = row[2] ? row[2] : "";
        e.cost        = row[3] ? std::atoi(row[3]) : 0;
        e.effectKey   = row[4] ? row[4] : "";
        list.push_back(e);
    }
    mysql_free_result(res);
    return list;
}

std::vector<PatternCatalogEntry> DatabaseManager::loadPatternsCatalog(std::string& outError) {
    std::vector<PatternCatalogEntry> list;
    if (!pimpl_->conn) { outError = "Not connected."; return list; }

    if (mysql_query(pimpl_->conn,
            "SELECT pattern_id, pattern_key, name, base_chips, base_mult "
            "FROM patterns_catalog ORDER BY pattern_id ASC") != 0) {
        outError = mysql_error(pimpl_->conn);
        return list;
    }
    MYSQL_RES* res = mysql_store_result(pimpl_->conn);
    if (!res) { outError = mysql_error(pimpl_->conn); return list; }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(res)) != nullptr) {
        PatternCatalogEntry e;
        e.patternId  = row[0] ? std::atoi(row[0]) : 0;
        e.patternKey = row[1] ? row[1] : "";
        e.name       = row[2] ? row[2] : "";
        e.baseChips  = row[3] ? std::atoi(row[3]) : 0;
        e.baseMult   = row[4] ? std::atoi(row[4]) : 0;
        list.push_back(e);
    }
    mysql_free_result(res);
    return list;
}

bool DatabaseManager::registerPlayer(const std::string& username, const std::string& password,
                                     int& outPlayerId, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }
    if (username.size() < 2 || password.size() < 3) {
        outError = "Username (>=2 chars) and Password (>=3 chars) required.";
        return false;
    }

    std::string hashed = auth::hashPassword(password);
    const char* sql = "INSERT INTO players (username, password_hash) VALUES (?, ?)";

    unsigned long uLen = static_cast<unsigned long>(username.size());
    unsigned long pLen = static_cast<unsigned long>(hashed.size());

    MYSQL_BIND b[2]{};
    b[0].buffer_type = MYSQL_TYPE_STRING; b[0].buffer = const_cast<char*>(username.c_str());
    b[0].buffer_length = uLen;            b[0].length = &uLen;
    b[1].buffer_type = MYSQL_TYPE_STRING; b[1].buffer = const_cast<char*>(hashed.c_str());
    b[1].buffer_length = pLen;            b[1].length = &pLen;

    StmtGuard stmt(pimpl_->conn);
    if (!stmt ||
        mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
        mysql_stmt_bind_param(stmt, b) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
        return false;
    }

    outPlayerId = static_cast<int>(mysql_stmt_insert_id(stmt));
    return true;
}

bool DatabaseManager::loginPlayer(const std::string& username, const std::string& password,
                                  int& outPlayerId, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    const char* sql = "SELECT player_id, password_hash FROM players WHERE username = ? LIMIT 1";
    unsigned long uLen = static_cast<unsigned long>(username.size());

    MYSQL_BIND param[1]{};
    param[0].buffer_type = MYSQL_TYPE_STRING;
    param[0].buffer = const_cast<char*>(username.c_str());
    param[0].buffer_length = uLen;
    param[0].length = &uLen;

    StmtGuard stmt(pimpl_->conn);
    if (!stmt ||
        mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
        mysql_stmt_bind_param(stmt, param) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
        return false;
    }

    int pId = 0;
    char hashBuf[256]{};
    unsigned long hashLen = 0;
    my_bool isNull[2]{};

    MYSQL_BIND resBind[2]{};
    resBind[0].buffer_type = MYSQL_TYPE_LONG;   resBind[0].buffer = &pId;
    resBind[0].is_null = &isNull[0];
    resBind[1].buffer_type = MYSQL_TYPE_STRING; resBind[1].buffer = hashBuf;
    resBind[1].buffer_length = sizeof(hashBuf); resBind[1].length = &hashLen;
    resBind[1].is_null = &isNull[1];

    if (mysql_stmt_bind_result(stmt, resBind) != 0 || mysql_stmt_store_result(stmt) != 0) {
        outError = mysql_stmt_error(stmt);
        return false;
    }

    if (mysql_stmt_fetch(stmt) != 0) {
        outError = "Invalid username or password.";
        return false;
    }

    std::string storedHash(hashBuf, hashLen);
    if (!auth::verifyPassword(password, storedHash)) {
        outError = "Invalid username or password.";
        return false;
    }

    outPlayerId = pId;
    return true;
}

bool DatabaseManager::createRun(int playerId, uint64_t seed, int& outRunId, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    {
        StmtGuard stmt(pimpl_->conn);
        const char* sql = "CALL sp_init_run(?, ?, @new_run_id)";
        MYSQL_BIND b[2]{};
        b[0].buffer_type = MYSQL_TYPE_LONG;     b[0].buffer = &playerId;
        b[1].buffer_type = MYSQL_TYPE_LONGLONG; b[1].buffer = &seed;
        b[1].is_unsigned = 1;

        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, b) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }
        while (mysql_stmt_next_result(stmt) == 0) {}
    }

    if (mysql_query(pimpl_->conn, "SELECT @new_run_id") != 0) {
        outError = mysql_error(pimpl_->conn);
        return false;
    }
    MYSQL_RES* res = mysql_store_result(pimpl_->conn);
    if (!res) { outError = mysql_error(pimpl_->conn); return false; }
    MYSQL_ROW row = mysql_fetch_row(res);
    outRunId = (row && row[0]) ? std::atoi(row[0]) : 0;
    mysql_free_result(res);

    if (outRunId <= 0) {
        outError = "sp_init_run returned invalid run_id.";
        return false;
    }
    return true;
}

int DatabaseManager::findActiveRunId(int playerId, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return 0; }

    const char* sql =
        "SELECT run_id FROM runs WHERE player_id = ? AND status = 'ACTIVE' "
        "ORDER BY run_id DESC LIMIT 1";
    MYSQL_BIND p[1]{};
    p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &playerId;

    StmtGuard stmt(pimpl_->conn);
    if (!stmt ||
        mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
        mysql_stmt_bind_param(stmt, p) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
        return 0;
    }

    int runId = 0;
    MYSQL_BIND r[1]{};
    r[0].buffer_type = MYSQL_TYPE_LONG; r[0].buffer = &runId;
    mysql_stmt_bind_result(stmt, r);
    mysql_stmt_store_result(stmt);
    if (mysql_stmt_fetch(stmt) == 0) return runId;
    return 0;
}

bool DatabaseManager::playerHasAnyRun(int playerId, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return true; }

    const char* sql = "SELECT COUNT(*) FROM runs WHERE player_id = ?";
    MYSQL_BIND p[1]{};
    p[0].buffer_type = MYSQL_TYPE_LONG;
    p[0].buffer = &playerId;

    StmtGuard stmt(pimpl_->conn);
    if (!stmt ||
        mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
        mysql_stmt_bind_param(stmt, p) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
        return true;
    }

    long long count = 0;
    MYSQL_BIND r[1]{};
    r[0].buffer_type = MYSQL_TYPE_LONGLONG;
    r[0].buffer = &count;
    mysql_stmt_bind_result(stmt, r);
    mysql_stmt_store_result(stmt);
    if (mysql_stmt_fetch(stmt) == 0) {
        return count > 0;
    }
    return false;
}

bool DatabaseManager::loadRunState(int runId, RunStateData& outState, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }
    outState = RunStateData{};

    // 1. Load runs row
    {
        const char* sql =
            "SELECT run_id, player_id, seed, current_round, target_score, "
            "total_score, gold, status, run_phase FROM runs WHERE run_id = ?";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, p) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }

        char statusBuf[16]{}, phaseBuf[16]{};
        unsigned long sLen = 0, phLen = 0;
        MYSQL_BIND r[9]{};
        r[0].buffer_type = MYSQL_TYPE_LONG;     r[0].buffer = &outState.runId;
        r[1].buffer_type = MYSQL_TYPE_LONG;     r[1].buffer = &outState.playerId;
        r[2].buffer_type = MYSQL_TYPE_LONGLONG; r[2].buffer = &outState.seed; r[2].is_unsigned = 1;
        r[3].buffer_type = MYSQL_TYPE_LONG;     r[3].buffer = &outState.currentRound;
        r[4].buffer_type = MYSQL_TYPE_LONGLONG; r[4].buffer = &outState.targetScore;
        r[5].buffer_type = MYSQL_TYPE_LONGLONG; r[5].buffer = &outState.totalScore;
        r[6].buffer_type = MYSQL_TYPE_LONG;     r[6].buffer = &outState.gold;
        r[7].buffer_type = MYSQL_TYPE_STRING;   r[7].buffer = statusBuf; r[7].buffer_length = sizeof(statusBuf); r[7].length = &sLen;
        r[8].buffer_type = MYSQL_TYPE_STRING;   r[8].buffer = phaseBuf;  r[8].buffer_length = sizeof(phaseBuf);  r[8].length = &phLen;

        mysql_stmt_bind_result(stmt, r);
        mysql_stmt_store_result(stmt);
        if (mysql_stmt_fetch(stmt) != 0) {
            outError = "Run not found.";
            return false;
        }
        outState.status.assign(statusBuf, sLen);
        outState.runPhase.assign(phaseBuf, phLen);
    }

    // 2. Load run_deck_cards
    {
        const char* sql =
            "SELECT run_card_id, card_id, IFNULL(stamp_id, 0), is_destroyed "
            "FROM run_deck_cards WHERE run_id = ? AND is_destroyed = FALSE ORDER BY run_card_id";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, p) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }

        DbDeckCardRow row{};
        my_bool destr = 0;
        MYSQL_BIND r[4]{};
        r[0].buffer_type = MYSQL_TYPE_LONG; r[0].buffer = &row.runCardId;
        r[1].buffer_type = MYSQL_TYPE_LONG; r[1].buffer = &row.cardId;
        r[2].buffer_type = MYSQL_TYPE_LONG; r[2].buffer = &row.stampId;
        r[3].buffer_type = MYSQL_TYPE_TINY; r[3].buffer = &destr;

        mysql_stmt_bind_result(stmt, r);
        mysql_stmt_store_result(stmt);
        while (mysql_stmt_fetch(stmt) == 0) {
            row.isDestroyed = (destr != 0);
            outState.deckCards.push_back(row);
        }
    }

    // 3. Load run_charms
    {
        const char* sql =
            "SELECT run_charm_id, charm_id, slot_index, scaling_bonus "
            "FROM run_charms WHERE run_id = ? ORDER BY slot_index";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, p) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }

        DbRunCharmRow row{};
        MYSQL_BIND r[4]{};
        r[0].buffer_type = MYSQL_TYPE_LONG; r[0].buffer = &row.runCharmId;
        r[1].buffer_type = MYSQL_TYPE_LONG; r[1].buffer = &row.charmId;
        r[2].buffer_type = MYSQL_TYPE_LONG; r[2].buffer = &row.slotIndex;
        r[3].buffer_type = MYSQL_TYPE_LONG; r[3].buffer = &row.scalingBonus;

        mysql_stmt_bind_result(stmt, r);
        mysql_stmt_store_result(stmt);
        while (mysql_stmt_fetch(stmt) == 0) {
            outState.charms.push_back(row);
        }
    }

    // 4. Load run_pattern_levels
    {
        const char* sql =
            "SELECT pattern_id, level FROM run_pattern_levels WHERE run_id = ?";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, p) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }

        DbPatternLevelRow row{};
        MYSQL_BIND r[2]{};
        r[0].buffer_type = MYSQL_TYPE_LONG; r[0].buffer = &row.patternId;
        r[1].buffer_type = MYSQL_TYPE_LONG; r[1].buffer = &row.level;

        mysql_stmt_bind_result(stmt, r);
        mysql_stmt_store_result(stmt);
        while (mysql_stmt_fetch(stmt) == 0) {
            outState.patternLevels.push_back(row);
        }
    }

    return true;
}

bool DatabaseManager::recordCompletedBoard(
    int runId,
    int roundNumber,
    const std::string& bossModifier,
    int64_t boardScore,
    int64_t bestLineScore,
    const std::array<std::optional<CardInstance>, 9>& grid,
    const std::vector<int>& shatteredRunCardIds,
    int alchemistLedgerScalingBonus,
    int64_t newTotalScore,
    int newGold,
    const std::string& newStatus,
    const std::string& newPhase,
    std::string& outError)
{
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    // 1. Insert round_boards
    int boardId = 0;
    {
        const char* sql =
            "INSERT INTO round_boards (run_id, round_number, boss_modifier, board_score, best_line_score) "
            "VALUES (?, ?, ?, ?, ?)";
        unsigned long bLen = static_cast<unsigned long>(bossModifier.size());
        my_bool bossNull = bossModifier.empty() ? 1 : 0;

        MYSQL_BIND b[5]{};
        b[0].buffer_type = MYSQL_TYPE_LONG;     b[0].buffer = &runId;
        b[1].buffer_type = MYSQL_TYPE_LONG;     b[1].buffer = &roundNumber;
        b[2].buffer_type = MYSQL_TYPE_STRING;   b[2].buffer = const_cast<char*>(bossModifier.c_str());
        b[2].buffer_length = bLen;              b[2].length = &bLen;
        b[2].is_null = &bossNull;
        b[3].buffer_type = MYSQL_TYPE_LONGLONG; b[3].buffer = &boardScore;
        b[4].buffer_type = MYSQL_TYPE_LONGLONG; b[4].buffer = &bestLineScore;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, b) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }
        boardId = static_cast<int>(mysql_stmt_insert_id(stmt));
    }

    // 2. Insert 9 board_placements rows
    for (int pos = 0; pos < 9; ++pos) {
        const char* sql =
            "INSERT INTO board_placements (board_id, grid_pos, run_card_id) VALUES (?, ?, ?)";
        int cardIdVal = grid[pos].has_value() ? grid[pos]->runCardId : 0;
        my_bool isNull = grid[pos].has_value() ? 0 : 1;

        MYSQL_BIND b[3]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &boardId;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &pos;
        b[2].buffer_type = MYSQL_TYPE_LONG; b[2].buffer = &cardIdVal;
        b[2].is_null = &isNull;

        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    // 3. Mark any shattered Prism Stamp cards destroyed
    for (int rcId : shatteredRunCardIds) {
        const char* sql = "UPDATE run_deck_cards SET is_destroyed = TRUE WHERE run_card_id = ?";
        MYSQL_BIND b[1]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &rcId;
        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    // 4. Persist Alchemist's Ledger scaling bonus if owned
    if (alchemistLedgerScalingBonus > 0) {
        const char* sql =
            "UPDATE run_charms rc JOIN charms_catalog cc ON rc.charm_id = cc.charm_id "
            "SET rc.scaling_bonus = ? "
            "WHERE rc.run_id = ? AND cc.effect_key = 'ALCHEMIST_LEDGER'";
        MYSQL_BIND b[2]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &alchemistLedgerScalingBonus;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &runId;
        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    // 5. Update runs row (fires trg_after_run_finish when status -> WON/LOST)
    {
        const char* sql = (newStatus == "ACTIVE")
            ? "UPDATE runs SET total_score = ?, gold = ?, status = ?, run_phase = ? WHERE run_id = ?"
            : "UPDATE runs SET total_score = ?, gold = ?, status = ?, run_phase = ?, ended_at = NOW() WHERE run_id = ?";

        unsigned long stLen = static_cast<unsigned long>(newStatus.size());
        unsigned long phLen = static_cast<unsigned long>(newPhase.size());

        MYSQL_BIND b[5]{};
        b[0].buffer_type = MYSQL_TYPE_LONGLONG; b[0].buffer = &newTotalScore;
        b[1].buffer_type = MYSQL_TYPE_LONG;     b[1].buffer = &newGold;
        b[2].buffer_type = MYSQL_TYPE_STRING;   b[2].buffer = const_cast<char*>(newStatus.c_str());
        b[2].buffer_length = stLen;             b[2].length = &stLen;
        b[3].buffer_type = MYSQL_TYPE_STRING;   b[3].buffer = const_cast<char*>(newPhase.c_str());
        b[3].buffer_length = phLen;             b[3].length = &phLen;
        b[4].buffer_type = MYSQL_TYPE_LONG;     b[4].buffer = &runId;

        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    return tx.commit();
}

bool DatabaseManager::advanceShopToNextRound(int runId, int nextRound, int64_t nextTargetScore,
                                             std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    const char* sql =
        "UPDATE runs SET current_round = ?, target_score = ?, status = 'ACTIVE', run_phase = 'ROUND' "
        "WHERE run_id = ?";
    MYSQL_BIND b[3]{};
    b[0].buffer_type = MYSQL_TYPE_LONG;     b[0].buffer = &nextRound;
    b[1].buffer_type = MYSQL_TYPE_LONGLONG; b[1].buffer = &nextTargetScore;
    b[2].buffer_type = MYSQL_TYPE_LONG;     b[2].buffer = &runId;
    return execSimpleUpdate(pimpl_->conn, sql, b, outError);
}

bool DatabaseManager::buyCharm(int runId, int roundNum, int charmId, int cost, int slotIndex,
                               int& outRunCharmId, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->conn, runId, cost, outError)) return false;

    // Insert into run_charms (trg_limit_charms enforces <= 5 charms at DB level!)
    {
        const char* sql = "INSERT INTO run_charms (run_id, charm_id, slot_index) VALUES (?, ?, ?)";
        MYSQL_BIND b[3]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &runId;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &charmId;
        b[2].buffer_type = MYSQL_TYPE_LONG; b[2].buffer = &slotIndex;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, b) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }
        outRunCharmId = static_cast<int>(mysql_stmt_insert_id(stmt));
    }

    if (!logShopTxInTx(pimpl_->conn, runId, roundNum, "BUY_CHARM", charmId, true, -cost, outError)) {
        return false;
    }

    return tx.commit();
}

bool DatabaseManager::sellCharm(int runId, int roundNum, int runCharmId, int refundGold,
                                std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    {
        const char* sql = "DELETE FROM run_charms WHERE run_charm_id = ? AND run_id = ?";
        MYSQL_BIND b[2]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &runCharmId;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &runId;
        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    if (!addGoldInTx(pimpl_->conn, runId, refundGold, outError)) return false;
    if (!logShopTxInTx(pimpl_->conn, runId, roundNum, "SELL_CHARM", runCharmId, true, refundGold, outError)) {
        return false;
    }

    return tx.commit();
}

bool DatabaseManager::applyStamp(int runId, int roundNum, int runCardId, int stampId, int cost,
                                 std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->conn, runId, cost, outError)) return false;

    {
        const char* sql =
            "UPDATE run_deck_cards SET stamp_id = ? WHERE run_card_id = ? AND run_id = ? AND is_destroyed = FALSE";
        MYSQL_BIND b[3]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &stampId;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &runCardId;
        b[2].buffer_type = MYSQL_TYPE_LONG; b[2].buffer = &runId;
        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    if (!logShopTxInTx(pimpl_->conn, runId, roundNum, "BUY_STAMP", stampId, true, -cost, outError)) {
        return false;
    }

    return tx.commit();
}

bool DatabaseManager::burnCard(int runId, int roundNum, int runCardId, int cost,
                               std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->conn, runId, cost, outError)) return false;

    {
        const char* sql =
            "UPDATE run_deck_cards SET is_destroyed = TRUE WHERE run_card_id = ? AND run_id = ?";
        MYSQL_BIND b[2]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &runCardId;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &runId;
        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    if (!logShopTxInTx(pimpl_->conn, runId, roundNum, "BURN_CARD", runCardId, true, -cost, outError)) {
        return false;
    }

    return tx.commit();
}

bool DatabaseManager::mirrorCard(int runId, int roundNum, int sourceRunCardId, int cost,
                                 int& outNewRunCardId, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->conn, runId, cost, outError)) return false;

    {
        const char* sql =
            "INSERT INTO run_deck_cards (run_id, card_id, stamp_id, is_destroyed) "
            "SELECT run_id, card_id, stamp_id, FALSE FROM run_deck_cards "
            "WHERE run_card_id = ? AND run_id = ? AND is_destroyed = FALSE";
        MYSQL_BIND b[2]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &sourceRunCardId;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, b) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return false;
        }
        outNewRunCardId = static_cast<int>(mysql_stmt_insert_id(stmt));
    }

    if (!logShopTxInTx(pimpl_->conn, runId, roundNum, "MIRROR_CARD", sourceRunCardId, true, -cost, outError)) {
        return false;
    }

    return tx.commit();
}

bool DatabaseManager::buyPatternTome(int runId, int roundNum, int patternId, int cost,
                                     std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->conn, runId, cost, outError)) return false;

    {
        const char* sql =
            "UPDATE run_pattern_levels SET level = level + 1 WHERE run_id = ? AND pattern_id = ?";
        MYSQL_BIND b[2]{};
        b[0].buffer_type = MYSQL_TYPE_LONG; b[0].buffer = &runId;
        b[1].buffer_type = MYSQL_TYPE_LONG; b[1].buffer = &patternId;
        if (!execSimpleUpdate(pimpl_->conn, sql, b, outError)) return false;
    }

    if (!logShopTxInTx(pimpl_->conn, runId, roundNum, "BUY_TOME", patternId, true, -cost, outError)) {
        return false;
    }

    return tx.commit();
}

bool DatabaseManager::rerollShop(int runId, int roundNum, int cost, std::string& outError) {
    if (!pimpl_->conn) { outError = "Not connected."; return false; }

    TxGuard tx(pimpl_->conn, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->conn, runId, cost, outError)) return false;
    if (!logShopTxInTx(pimpl_->conn, runId, roundNum, "REROLL", 0, false, -cost, outError)) {
        return false;
    }

    return tx.commit();
}

std::vector<LeaderboardEntry> DatabaseManager::loadLeaderboard(int limit, std::string& outError) {
    std::vector<LeaderboardEntry> list;
    if (!pimpl_->conn) { outError = "Not connected."; return list; }

    const char* sql =
        "SELECT run_id, username, total_score, round_reached, seed, status, active_charms "
        "FROM v_global_leaderboard LIMIT ?";
    MYSQL_BIND p[1]{};
    p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &limit;

    StmtGuard stmt(pimpl_->conn);
    if (!stmt ||
        mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
        mysql_stmt_bind_param(stmt, p) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
        return list;
    }

    LeaderboardEntry row{};
    char userBuf[64]{}, statusBuf[16]{};
    unsigned long uLen = 0, sLen = 0;

    MYSQL_BIND r[7]{};
    r[0].buffer_type = MYSQL_TYPE_LONG;     r[0].buffer = &row.runId;
    r[1].buffer_type = MYSQL_TYPE_STRING;   r[1].buffer = userBuf; r[1].buffer_length = sizeof(userBuf); r[1].length = &uLen;
    r[2].buffer_type = MYSQL_TYPE_LONGLONG; r[2].buffer = &row.totalScore;
    r[3].buffer_type = MYSQL_TYPE_LONG;     r[3].buffer = &row.roundReached;
    r[4].buffer_type = MYSQL_TYPE_LONGLONG; r[4].buffer = &row.seed; r[4].is_unsigned = 1;
    r[5].buffer_type = MYSQL_TYPE_STRING;   r[5].buffer = statusBuf; r[5].buffer_length = sizeof(statusBuf); r[5].length = &sLen;
    r[6].buffer_type = MYSQL_TYPE_LONG;     r[6].buffer = &row.activeCharms;

    mysql_stmt_bind_result(stmt, r);
    mysql_stmt_store_result(stmt);
    while (mysql_stmt_fetch(stmt) == 0) {
        row.username.assign(userBuf, uLen);
        row.status.assign(statusBuf, sLen);
        list.push_back(row);
    }
    return list;
}

RunBuildDetails DatabaseManager::loadRunBuildDetails(int runId, std::string& outError) {
    RunBuildDetails details;
    if (!pimpl_->conn) { outError = "Not connected."; return details; }

    // Charms in run
    {
        const char* sql =
            "SELECT cc.name, rc.scaling_bonus "
            "FROM run_charms rc JOIN charms_catalog cc ON rc.charm_id = cc.charm_id "
            "WHERE rc.run_id = ? ORDER BY rc.slot_index";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (stmt &&
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) == 0 &&
            mysql_stmt_bind_param(stmt, p) == 0 &&
            mysql_stmt_execute(stmt) == 0) {
            char nameBuf[128]{};
            unsigned long nLen = 0;
            int bonus = 0;
            MYSQL_BIND r[2]{};
            r[0].buffer_type = MYSQL_TYPE_STRING; r[0].buffer = nameBuf; r[0].buffer_length = sizeof(nameBuf); r[0].length = &nLen;
            r[1].buffer_type = MYSQL_TYPE_LONG;   r[1].buffer = &bonus;
            mysql_stmt_bind_result(stmt, r);
            mysql_stmt_store_result(stmt);
            while (mysql_stmt_fetch(stmt) == 0) {
                details.charms.push_back({std::string(nameBuf, nLen), bonus});
            }
        }
    }

    // Upgraded pattern levels (level > 1)
    {
        const char* sql =
            "SELECT pc.name, rpl.level "
            "FROM run_pattern_levels rpl JOIN patterns_catalog pc ON rpl.pattern_id = pc.pattern_id "
            "WHERE rpl.run_id = ? AND rpl.level > 1 ORDER BY rpl.level DESC";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (stmt &&
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) == 0 &&
            mysql_stmt_bind_param(stmt, p) == 0 &&
            mysql_stmt_execute(stmt) == 0) {
            char nameBuf[128]{};
            unsigned long nLen = 0;
            int lvl = 1;
            MYSQL_BIND r[2]{};
            r[0].buffer_type = MYSQL_TYPE_STRING; r[0].buffer = nameBuf; r[0].buffer_length = sizeof(nameBuf); r[0].length = &nLen;
            r[1].buffer_type = MYSQL_TYPE_LONG;   r[1].buffer = &lvl;
            mysql_stmt_bind_result(stmt, r);
            mysql_stmt_store_result(stmt);
            while (mysql_stmt_fetch(stmt) == 0) {
                details.patternLevels.emplace_back(std::string(nameBuf, nLen), lvl);
            }
        }
    }

    // Round boards summary
    {
        const char* sql =
            "SELECT round_number, board_score, best_line_score, IFNULL(boss_modifier, '') "
            "FROM round_boards WHERE run_id = ? ORDER BY round_number";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &runId;

        StmtGuard stmt(pimpl_->conn);
        if (stmt &&
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) == 0 &&
            mysql_stmt_bind_param(stmt, p) == 0 &&
            mysql_stmt_execute(stmt) == 0) {
            RunBoardSummary b{};
            char bossBuf[64]{};
            unsigned long bLen = 0;
            MYSQL_BIND r[4]{};
            r[0].buffer_type = MYSQL_TYPE_LONG;     r[0].buffer = &b.roundNumber;
            r[1].buffer_type = MYSQL_TYPE_LONGLONG; r[1].buffer = &b.boardScore;
            r[2].buffer_type = MYSQL_TYPE_LONGLONG; r[2].buffer = &b.bestLineScore;
            r[3].buffer_type = MYSQL_TYPE_STRING;   r[3].buffer = bossBuf; r[3].buffer_length = sizeof(bossBuf); r[3].length = &bLen;
            mysql_stmt_bind_result(stmt, r);
            mysql_stmt_store_result(stmt);
            while (mysql_stmt_fetch(stmt) == 0) {
                b.bossModifier.assign(bossBuf, bLen);
                details.boards.push_back(b);
            }
        }
    }

    outError.clear();
    return details;
}

PlayerAnalytics DatabaseManager::loadPlayerAnalytics(int playerId, std::string& outError) {
    PlayerAnalytics a;
    if (!pimpl_->conn) { outError = "Not connected."; return a; }

    // 1. Player summary + Avg Board Score + Total Gold Spent
    {
        const char* sql =
            "SELECT p.username, p.high_score, p.total_wins, "
            "       COUNT(DISTINCT r.run_id) AS total_runs, "
            "       IFNULL(AVG(rb.board_score), 0) AS avg_board, "
            "       IFNULL((SELECT SUM(-st.gold_delta) FROM shop_transactions st "
            "               JOIN runs r2 ON st.run_id = r2.run_id "
            "               WHERE r2.player_id = p.player_id AND st.gold_delta < 0), 0) AS gold_spent "
            "FROM players p "
            "LEFT JOIN runs r ON p.player_id = r.player_id "
            "LEFT JOIN round_boards rb ON r.run_id = rb.run_id "
            "WHERE p.player_id = ? "
            "GROUP BY p.player_id, p.username, p.high_score, p.total_wins";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &playerId;

        StmtGuard stmt(pimpl_->conn);
        if (!stmt ||
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) != 0 ||
            mysql_stmt_bind_param(stmt, p) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            outError = stmt ? mysql_stmt_error(stmt) : mysql_error(pimpl_->conn);
            return a;
        }

        char uBuf[64]{};
        unsigned long uLen = 0;
        MYSQL_BIND r[6]{};
        r[0].buffer_type = MYSQL_TYPE_STRING;   r[0].buffer = uBuf; r[0].buffer_length = sizeof(uBuf); r[0].length = &uLen;
        r[1].buffer_type = MYSQL_TYPE_LONGLONG; r[1].buffer = &a.highScore;
        r[2].buffer_type = MYSQL_TYPE_LONG;     r[2].buffer = &a.totalWins;
        r[3].buffer_type = MYSQL_TYPE_LONG;     r[3].buffer = &a.totalRuns;
        r[4].buffer_type = MYSQL_TYPE_DOUBLE;   r[4].buffer = &a.avgBoardScore;
        r[5].buffer_type = MYSQL_TYPE_LONGLONG; r[5].buffer = &a.totalGoldSpent;

        mysql_stmt_bind_result(stmt, r);
        mysql_stmt_store_result(stmt);
        if (mysql_stmt_fetch(stmt) == 0) {
            a.username.assign(uBuf, uLen);
        }
    }

    // 2. Most bought Charm (GROUP BY + HAVING)
    {
        const char* sql =
            "SELECT cc.name, COUNT(*) AS buy_count "
            "FROM shop_transactions st "
            "JOIN runs r ON st.run_id = r.run_id "
            "JOIN charms_catalog cc ON st.reference_id = cc.charm_id "
            "WHERE r.player_id = ? AND st.action_type = 'BUY_CHARM' "
            "GROUP BY cc.charm_id, cc.name "
            "HAVING COUNT(*) >= 1 "
            "ORDER BY buy_count DESC LIMIT 1";
        MYSQL_BIND p[1]{};
        p[0].buffer_type = MYSQL_TYPE_LONG; p[0].buffer = &playerId;

        StmtGuard stmt(pimpl_->conn);
        if (stmt &&
            mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(std::strlen(sql))) == 0 &&
            mysql_stmt_bind_param(stmt, p) == 0 &&
            mysql_stmt_execute(stmt) == 0) {
            char cBuf[64]{};
            unsigned long cLen = 0;
            int cnt = 0;
            MYSQL_BIND r[2]{};
            r[0].buffer_type = MYSQL_TYPE_STRING; r[0].buffer = cBuf; r[0].buffer_length = sizeof(cBuf); r[0].length = &cLen;
            r[1].buffer_type = MYSQL_TYPE_LONG;   r[1].buffer = &cnt;
            mysql_stmt_bind_result(stmt, r);
            mysql_stmt_store_result(stmt);
            if (mysql_stmt_fetch(stmt) == 0) {
                a.favoriteCharm.assign(cBuf, cLen);
                a.favoriteCharmCount = cnt;
            }
        }
    }

    return a;
}

} // namespace ga