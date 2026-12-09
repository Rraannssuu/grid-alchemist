#include "db/DatabaseManager.hpp"
#include "core/Hash.hpp"
#include <sqlite3.h>
#include <cstring>

namespace ga {

namespace {

Suit parseSuit(const std::string& str) {
    if (str == "HEARTS")   return Suit::HEARTS;
    if (str == "DIAMONDS") return Suit::DIAMONDS;
    if (str == "CLUBS")    return Suit::CLUBS;
    return Suit::SPADES;
}

std::string colStr(sqlite3_stmt* s, int col) {
    const unsigned char* txt = sqlite3_column_text(s, col);
    int bytes = sqlite3_column_bytes(s, col);
    return txt ? std::string(reinterpret_cast<const char*>(txt), bytes) : std::string{};
}

struct StmtWrap {
    sqlite3_stmt* stmt = nullptr;
    ~StmtWrap() { if (stmt) sqlite3_finalize(stmt); }
    operator sqlite3_stmt*() const { return stmt; }
};

class SqliteTxGuard {
public:
    SqliteTxGuard(sqlite3* db, std::string& err) : db_(db), err_(err) {
        char* msg = nullptr;
        if (sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, &msg) != SQLITE_OK) {
            err_ = msg ? msg : sqlite3_errmsg(db_);
            if (msg) sqlite3_free(msg);
            active_ = false;
        } else {
            active_ = true;
        }
    }
    ~SqliteTxGuard() {
        if (active_ && !committed_) {
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        }
    }
    bool ok() const { return active_; }
    bool commit() {
        if (!active_) return false;
        char* msg = nullptr;
        if (sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, &msg) != SQLITE_OK) {
            err_ = msg ? msg : sqlite3_errmsg(db_);
            if (msg) sqlite3_free(msg);
            return false;
        }
        committed_ = true;
        return true;
    }

private:
    sqlite3* db_;
    std::string& err_;
    bool active_ = false;
    bool committed_ = false;
};

bool execSql(sqlite3* db, const char* sql, std::string& outError) {
    char* msg = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &msg) != SQLITE_OK) {
        outError = msg ? msg : sqlite3_errmsg(db);
        if (msg) sqlite3_free(msg);
        return false;
    }
    return true;
}

bool deductGoldInTx(sqlite3* db, int runId, int cost, std::string& outError) {
    const char* sql =
        "UPDATE runs SET gold = gold - ?1 "
        "WHERE run_id = ?2 AND status IN ('ACTIVE', 'WON') AND gold >= ?3;";
    StmtWrap s;
    if (sqlite3_prepare_v2(db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    sqlite3_bind_int(s, 1, cost);
    sqlite3_bind_int(s, 2, runId);
    sqlite3_bind_int(s, 3, cost);
    if (sqlite3_step(s) != SQLITE_DONE) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    if (sqlite3_changes(db) == 0) {
        outError = "Insufficient gold or inactive run.";
        return false;
    }
    return true;
}

bool addGoldInTx(sqlite3* db, int runId, int delta, std::string& outError) {
    const char* sql = "UPDATE runs SET gold = gold + ?1 WHERE run_id = ?2;";
    StmtWrap s;
    if (sqlite3_prepare_v2(db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    sqlite3_bind_int(s, 1, delta);
    sqlite3_bind_int(s, 2, runId);
    if (sqlite3_step(s) != SQLITE_DONE) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    return true;
}

bool logShopTxInTx(sqlite3* db, int runId, int roundNum,
                   const std::string& actionType, int refId, bool hasRef,
                   int goldDelta, std::string& outError) {
    const char* sql =
        "INSERT INTO shop_transactions (run_id, round_number, action_type, reference_id, gold_delta) "
        "VALUES (?1, ?2, ?3, ?4, ?5);";
    StmtWrap s;
    if (sqlite3_prepare_v2(db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    sqlite3_bind_int(s, 1, runId);
    sqlite3_bind_int(s, 2, roundNum);
    sqlite3_bind_text(s, 3, actionType.c_str(), static_cast<int>(actionType.size()), SQLITE_TRANSIENT);
    if (hasRef) sqlite3_bind_int(s, 4, refId);
    else sqlite3_bind_null(s, 4);
    sqlite3_bind_int(s, 5, goldDelta);

    if (sqlite3_step(s) != SQLITE_DONE) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    return true;
}

bool initSchemaAndSeed(sqlite3* db, std::string& outError) {
    const char* ddl = R"SQL(
        PRAGMA foreign_keys = ON;
        PRAGMA journal_mode = WAL;
        PRAGMA busy_timeout = 3000;

        CREATE TABLE IF NOT EXISTS cards_catalog (
            card_id     INTEGER PRIMARY KEY AUTOINCREMENT,
            suit        TEXT NOT NULL CHECK(suit IN ('SPADES', 'HEARTS', 'DIAMONDS', 'CLUBS')),
            rank_name   TEXT NOT NULL,
            rank_order  INTEGER NOT NULL,
            point_value INTEGER NOT NULL,
            UNIQUE(suit, rank_order)
        );

        CREATE TABLE IF NOT EXISTS charms_catalog (
            charm_id    INTEGER PRIMARY KEY AUTOINCREMENT,
            name        TEXT NOT NULL,
            description TEXT NOT NULL,
            cost        INTEGER NOT NULL,
            effect_key  TEXT NOT NULL UNIQUE
        );

        CREATE TABLE IF NOT EXISTS stamps_catalog (
            stamp_id    INTEGER PRIMARY KEY AUTOINCREMENT,
            name        TEXT NOT NULL,
            description TEXT NOT NULL,
            cost        INTEGER NOT NULL,
            effect_key  TEXT NOT NULL UNIQUE
        );

        CREATE TABLE IF NOT EXISTS patterns_catalog (
            pattern_id  INTEGER PRIMARY KEY AUTOINCREMENT,
            pattern_key TEXT NOT NULL UNIQUE,
            name        TEXT NOT NULL,
            base_chips  INTEGER NOT NULL,
            base_mult   INTEGER NOT NULL
        );

        CREATE TABLE IF NOT EXISTS players (
            player_id     INTEGER PRIMARY KEY AUTOINCREMENT,
            username      TEXT NOT NULL UNIQUE,
            password_hash TEXT NOT NULL,
            high_score    INTEGER NOT NULL DEFAULT 0,
            total_wins    INTEGER NOT NULL DEFAULT 0,
            created_at    TEXT NOT NULL DEFAULT (datetime('now'))
        );

        CREATE TABLE IF NOT EXISTS runs (
            run_id        INTEGER PRIMARY KEY AUTOINCREMENT,
            player_id     INTEGER NOT NULL REFERENCES players(player_id) ON DELETE CASCADE,
            seed          INTEGER NOT NULL,
            current_round INTEGER NOT NULL DEFAULT 1,
            target_score  INTEGER NOT NULL DEFAULT 300,
            total_score   INTEGER NOT NULL DEFAULT 0,
            gold          INTEGER NOT NULL DEFAULT 0,
            status        TEXT NOT NULL DEFAULT 'ACTIVE' CHECK(status IN ('ACTIVE', 'WON', 'LOST')),
            run_phase     TEXT NOT NULL DEFAULT 'ROUND' CHECK(run_phase IN ('ROUND', 'SHOP')),
            started_at    TEXT NOT NULL DEFAULT (datetime('now')),
            ended_at      TEXT NULL
        );

        CREATE TABLE IF NOT EXISTS run_deck_cards (
            run_card_id  INTEGER PRIMARY KEY AUTOINCREMENT,
            run_id       INTEGER NOT NULL REFERENCES runs(run_id) ON DELETE CASCADE,
            card_id      INTEGER NOT NULL REFERENCES cards_catalog(card_id),
            stamp_id     INTEGER NULL REFERENCES stamps_catalog(stamp_id),
            is_destroyed INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS run_charms (
            run_charm_id  INTEGER PRIMARY KEY AUTOINCREMENT,
            run_id        INTEGER NOT NULL REFERENCES runs(run_id) ON DELETE CASCADE,
            charm_id      INTEGER NOT NULL REFERENCES charms_catalog(charm_id),
            slot_index    INTEGER NOT NULL CHECK(slot_index BETWEEN 0 AND 4),
            scaling_bonus INTEGER NOT NULL DEFAULT 0,
            UNIQUE(run_id, slot_index)
        );

        CREATE TABLE IF NOT EXISTS run_pattern_levels (
            run_id     INTEGER NOT NULL REFERENCES runs(run_id) ON DELETE CASCADE,
            pattern_id INTEGER NOT NULL REFERENCES patterns_catalog(pattern_id),
            level      INTEGER NOT NULL DEFAULT 1,
            PRIMARY KEY (run_id, pattern_id)
        );

        CREATE TABLE IF NOT EXISTS round_boards (
            board_id        INTEGER PRIMARY KEY AUTOINCREMENT,
            run_id          INTEGER NOT NULL REFERENCES runs(run_id) ON DELETE CASCADE,
            round_number    INTEGER NOT NULL,
            boss_modifier   TEXT NULL,
            board_score     INTEGER NOT NULL,
            best_line_score INTEGER NOT NULL,
            created_at      TEXT NOT NULL DEFAULT (datetime('now')),
            UNIQUE(run_id, round_number)
        );

        CREATE TABLE IF NOT EXISTS board_placements (
            board_id    INTEGER NOT NULL REFERENCES round_boards(board_id) ON DELETE CASCADE,
            grid_pos    INTEGER NOT NULL CHECK(grid_pos BETWEEN 0 AND 8),
            run_card_id INTEGER NULL REFERENCES run_deck_cards(run_card_id),
            PRIMARY KEY (board_id, grid_pos)
        );

        CREATE TABLE IF NOT EXISTS shop_transactions (
            tx_id        INTEGER PRIMARY KEY AUTOINCREMENT,
            run_id       INTEGER NOT NULL REFERENCES runs(run_id) ON DELETE CASCADE,
            round_number INTEGER NOT NULL,
            action_type  TEXT NOT NULL CHECK(action_type IN ('BUY_CHARM','SELL_CHARM','BUY_STAMP','BURN_CARD','MIRROR_CARD','BUY_TOME','REROLL')),
            reference_id INTEGER NULL,
            gold_delta   INTEGER NOT NULL,
            created_at   TEXT NOT NULL DEFAULT (datetime('now'))
        );

        CREATE TRIGGER IF NOT EXISTS trg_limit_charms
        BEFORE INSERT ON run_charms
        FOR EACH ROW
        WHEN (SELECT COUNT(*) FROM run_charms WHERE run_id = NEW.run_id) >= 5
        BEGIN
            SELECT RAISE(ABORT, 'Maximum of 5 active charms allowed per run.');
        END;

        CREATE TRIGGER IF NOT EXISTS trg_after_run_finish
        AFTER UPDATE OF status ON runs
        FOR EACH ROW
        WHEN OLD.status = 'ACTIVE' AND NEW.status IN ('WON', 'LOST')
        BEGIN
            UPDATE players
            SET high_score = MAX(high_score, NEW.total_score),
                total_wins = total_wins + CASE WHEN NEW.status = 'WON' THEN 1 ELSE 0 END
            WHERE player_id = NEW.player_id;
        END;

        CREATE VIEW IF NOT EXISTS v_global_leaderboard AS
        SELECT
            r.run_id,
            p.username,
            r.total_score,
            r.current_round AS round_reached,
            r.seed,
            r.status,
            COUNT(rc.run_charm_id) AS active_charms,
            r.started_at,
            r.ended_at
        FROM runs r
        JOIN players p ON r.player_id = p.player_id
        LEFT JOIN run_charms rc ON r.run_id = rc.run_id
        WHERE r.status IN ('WON', 'LOST')
        GROUP BY r.run_id, p.username, r.total_score, r.current_round, r.seed, r.status, r.started_at, r.ended_at
        ORDER BY r.total_score DESC, r.current_round DESC;
    )SQL";

    if (!execSql(db, ddl, outError)) return false;

    int cardCount = 0;
    {
        StmtWrap s;
        if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM cards_catalog;", -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(db);
            return false;
        }
        if (sqlite3_step(s) == SQLITE_ROW) cardCount = sqlite3_column_int(s, 0);
    }

    if (cardCount == 0) {
        SqliteTxGuard tx(db, outError);
        if (!tx.ok()) return false;

        const char* seedSql = R"SQL(
            INSERT INTO cards_catalog (suit, rank_name, rank_order, point_value)
            SELECT s.suit, r.rank_name, r.rank_order, r.point_value
            FROM (
                SELECT 'SPADES' AS suit UNION ALL SELECT 'HEARTS' UNION ALL
                SELECT 'DIAMONDS' UNION ALL SELECT 'CLUBS'
            ) s
            CROSS JOIN (
                SELECT 'A' AS rank_name, 1 AS rank_order, 1 AS point_value UNION ALL
                SELECT '2',2,2 UNION ALL SELECT '3',3,3 UNION ALL SELECT '4',4,4 UNION ALL
                SELECT '5',5,5 UNION ALL SELECT '6',6,6 UNION ALL SELECT '7',7,7 UNION ALL
                SELECT '8',8,8 UNION ALL SELECT '9',9,9 UNION ALL SELECT '10',10,10 UNION ALL
                SELECT 'J',11,10 UNION ALL SELECT 'Q',12,10 UNION ALL SELECT 'K',13,10
            ) r;

            INSERT INTO charms_catalog (name, description, cost, effect_key) VALUES
            ('Cornerstone',       'Cards in corner slots (0,2,6,8) add their Chips twice.',          6,  'CORNERSTONE'),
            ('Center of Gravity', 'Card in Center slot (4) counts as Wild Suit for Flushes.',        8,  'CENTER_WILD'),
            ('Twin Suns',         'Hearts and Diamonds count as the same Suit.',                     7,  'TWIN_SUNS'),
            ('Shadow Pact',       'Spades and Clubs count as the same Suit.',                        7,  'SHADOW_PACT'),
            ('Oddity',            'Odd rank_order cards grant +2 Mult per line they score in.',      5,  'ODDITY'),
            ('Even Keel',         'Even rank_order cards grant +25 Chips per line they score in.',   5,  'EVEN_KEEL'),
            ('Alchemist Ledger',  'Permanently gains +10 Chips whenever Alchemy 15 or 21 triggers.', 9,  'ALCHEMIST_LEDGER'),
            ('Echo Chamber',      'All Horizontal Rows re-trigger their patterns a second time.',   10,  'ECHO_CHAMBER'),
            ('Golden Ratio',      'Earn +$1 at end of round for every Run triggered on the board.',   6,  'GOLDEN_RATIO'),
            ('Minimalist',        'Gain x2 Mult on every line if deck has 40 or fewer cards.',       8,  'MINIMALIST');

            INSERT INTO stamps_catalog (name, description, cost, effect_key) VALUES
            ('Gold Stamp',  'Immediately grants +$3 when placed on the grid.',                       4, 'GOLD_STAMP'),
            ('Echo Stamp',  'Card Chips & Stamp effects trigger twice on every line.',               6, 'ECHO_STAMP'),
            ('Prism Stamp', 'Multiplies line score by x1.5 (25% chance to shatter after round).',    7, 'PRISM_STAMP'),
            ('Wild Stamp',  'Card counts as all 4 Suits for Flushes.',                               6, 'WILD_STAMP'),
            ('Zero Stamp',  'Sets point_value = 0 and adds +60 Chips.',                              5, 'ZERO_STAMP');

            INSERT INTO patterns_catalog (pattern_key, name, base_chips, base_mult) VALUES
            ('PAIR',        'Pair',        15, 1),
            ('COLOR_WAVE',  'Color Wave',  20, 1),
            ('ALCHEMY_15',  'Alchemy 15',  35, 2),
            ('FLUSH',       'Flush',       40, 2),
            ('ALCHEMY_21',  'Alchemy 21',  45, 3),
            ('RUN',         'Run',         50, 3),
            ('ORDERED_RUN', 'Ordered Run', 50, 6),
            ('TRIPS',       'Trips',       80, 4);
        )SQL";

        if (!execSql(db, seedSql, outError)) return false;
        if (!tx.commit()) return false;
    }

    return true;
}

} // namespace

struct DatabaseManager::Impl {
    sqlite3* db = nullptr;
};

DatabaseManager::DatabaseManager() : pimpl_(std::make_unique<Impl>()) {}

DatabaseManager::~DatabaseManager() {
    if (pimpl_->db) {
        sqlite3_close(pimpl_->db);
        pimpl_->db = nullptr;
    }
}

bool DatabaseManager::connect(const DbConfig& config, std::string& outError) {
    if (pimpl_->db) {
        sqlite3_close(pimpl_->db);
        pimpl_->db = nullptr;
    }

    std::string dbPath = config.database.empty() ? "grid_alchemist.db" : config.database;
    if (dbPath.find('.') == std::string::npos && dbPath.find('/') == std::string::npos) {
        dbPath += ".db";
    }

    if (sqlite3_open(dbPath.c_str(), &pimpl_->db) != SQLITE_OK) {
        outError = pimpl_->db ? sqlite3_errmsg(pimpl_->db) : "sqlite3_open failed.";
        if (pimpl_->db) {
            sqlite3_close(pimpl_->db);
            pimpl_->db = nullptr;
        }
        return false;
    }

    return initSchemaAndSeed(pimpl_->db, outError);
}

bool DatabaseManager::isConnected() const {
    return pimpl_->db != nullptr;
}

std::vector<CardCatalogEntry> DatabaseManager::loadCardsCatalog(std::string& outError) {
    std::vector<CardCatalogEntry> cards;
    if (!pimpl_->db) { outError = "Not connected."; return cards; }

    const char* sql = "SELECT card_id, suit, rank_name, rank_order, point_value FROM cards_catalog ORDER BY card_id ASC;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return cards;
    }
    while (sqlite3_step(s) == SQLITE_ROW) {
        CardCatalogEntry e;
        e.cardId     = sqlite3_column_int(s, 0);
        e.suit       = parseSuit(colStr(s, 1));
        e.rankName   = colStr(s, 2);
        e.rankOrder  = sqlite3_column_int(s, 3);
        e.pointValue = sqlite3_column_int(s, 4);
        cards.push_back(e);
    }
    return cards;
}

std::vector<CharmCatalogEntry> DatabaseManager::loadCharmsCatalog(std::string& outError) {
    std::vector<CharmCatalogEntry> list;
    if (!pimpl_->db) { outError = "Not connected."; return list; }

    const char* sql = "SELECT charm_id, name, description, cost, effect_key FROM charms_catalog ORDER BY charm_id ASC;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return list;
    }
    while (sqlite3_step(s) == SQLITE_ROW) {
        CharmCatalogEntry e;
        e.charmId     = sqlite3_column_int(s, 0);
        e.name        = colStr(s, 1);
        e.description = colStr(s, 2);
        e.cost        = sqlite3_column_int(s, 3);
        e.effectKey   = colStr(s, 4);
        list.push_back(e);
    }
    return list;
}

std::vector<StampCatalogEntry> DatabaseManager::loadStampsCatalog(std::string& outError) {
    std::vector<StampCatalogEntry> list;
    if (!pimpl_->db) { outError = "Not connected."; return list; }

    const char* sql = "SELECT stamp_id, name, description, cost, effect_key FROM stamps_catalog ORDER BY stamp_id ASC;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return list;
    }
    while (sqlite3_step(s) == SQLITE_ROW) {
        StampCatalogEntry e;
        e.stampId     = sqlite3_column_int(s, 0);
        e.name        = colStr(s, 1);
        e.description = colStr(s, 2);
        e.cost        = sqlite3_column_int(s, 3);
        e.effectKey   = colStr(s, 4);
        list.push_back(e);
    }
    return list;
}

std::vector<PatternCatalogEntry> DatabaseManager::loadPatternsCatalog(std::string& outError) {
    std::vector<PatternCatalogEntry> list;
    if (!pimpl_->db) { outError = "Not connected."; return list; }

    const char* sql = "SELECT pattern_id, pattern_key, name, base_chips, base_mult FROM patterns_catalog ORDER BY pattern_id ASC;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return list;
    }
    while (sqlite3_step(s) == SQLITE_ROW) {
        PatternCatalogEntry e;
        e.patternId  = sqlite3_column_int(s, 0);
        e.patternKey = colStr(s, 1);
        e.name       = colStr(s, 2);
        e.baseChips  = sqlite3_column_int(s, 3);
        e.baseMult   = sqlite3_column_int(s, 4);
        list.push_back(e);
    }
    return list;
}

bool DatabaseManager::registerPlayer(const std::string& username, const std::string& password,
                                     int& outPlayerId, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }
    if (username.size() < 2 || password.size() < 3) {
        outError = "Username (>=2 chars) and Password (>=3 chars) required.";
        return false;
    }

    std::string hashed = auth::hashPassword(password);
    const char* sql = "INSERT INTO players (username, password_hash) VALUES (?1, ?2);";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return false;
    }
    sqlite3_bind_text(s, 1, username.c_str(), static_cast<int>(username.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, hashed.c_str(), static_cast<int>(hashed.size()), SQLITE_TRANSIENT);

    if (sqlite3_step(s) != SQLITE_DONE) {
        outError = sqlite3_errmsg(pimpl_->db);
        return false;
    }
    outPlayerId = static_cast<int>(sqlite3_last_insert_rowid(pimpl_->db));
    return true;
}

bool DatabaseManager::loginPlayer(const std::string& username, const std::string& password,
                                  int& outPlayerId, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    const char* sql = "SELECT player_id, password_hash FROM players WHERE username = ?1 LIMIT 1;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return false;
    }
    sqlite3_bind_text(s, 1, username.c_str(), static_cast<int>(username.size()), SQLITE_TRANSIENT);

    if (sqlite3_step(s) != SQLITE_ROW) {
        outError = "Invalid username or password.";
        return false;
    }
    int pId = sqlite3_column_int(s, 0);
    std::string storedHash = colStr(s, 1);

    if (!auth::verifyPassword(password, storedHash)) {
        outError = "Invalid username or password.";
        return false;
    }
    outPlayerId = pId;
    return true;
}

bool DatabaseManager::createRun(int playerId, uint64_t seed, int& outRunId, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    {
        const char* sql =
            "INSERT INTO runs (player_id, seed, current_round, target_score, total_score, gold, status, run_phase) "
            "VALUES (?1, ?2, 1, 300, 0, 0, 'ACTIVE', 'ROUND');";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, playerId);
        sqlite3_bind_int64(s, 2, static_cast<sqlite3_int64>(seed));
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        outRunId = static_cast<int>(sqlite3_last_insert_rowid(pimpl_->db));
    }

    {
        const char* sql =
            "INSERT INTO run_deck_cards (run_id, card_id, stamp_id, is_destroyed) "
            "SELECT ?1, card_id, NULL, 0 FROM cards_catalog ORDER BY card_id;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, outRunId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    {
        const char* sql =
            "INSERT INTO run_pattern_levels (run_id, pattern_id, level) "
            "SELECT ?1, pattern_id, 1 FROM patterns_catalog;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, outRunId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    return tx.commit();
}

int DatabaseManager::findActiveRunId(int playerId, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return 0; }

    const char* sql =
        "SELECT run_id FROM runs WHERE player_id = ?1 AND status = 'ACTIVE' "
        "ORDER BY run_id DESC LIMIT 1;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return 0;
    }
    sqlite3_bind_int(s, 1, playerId);
    if (sqlite3_step(s) == SQLITE_ROW) {
        return sqlite3_column_int(s, 0);
    }
    return 0;
}

bool DatabaseManager::playerHasAnyRun(int playerId, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return true; }

    const char* sql = "SELECT COUNT(*) FROM runs WHERE player_id = ?1;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return true;
    }
    sqlite3_bind_int(s, 1, playerId);
    if (sqlite3_step(s) == SQLITE_ROW) {
        return sqlite3_column_int64(s, 0) > 0;
    }
    return false;
}

bool DatabaseManager::loadRunState(int runId, RunStateData& outState, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }
    outState = RunStateData{};

    {
        const char* sql =
            "SELECT run_id, player_id, seed, current_round, target_score, "
            "total_score, gold, status, run_phase FROM runs WHERE run_id = ?1;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runId);
        if (sqlite3_step(s) != SQLITE_ROW) {
            outError = "Run not found.";
            return false;
        }
        outState.runId        = sqlite3_column_int(s, 0);
        outState.playerId     = sqlite3_column_int(s, 1);
        outState.seed         = static_cast<uint64_t>(sqlite3_column_int64(s, 2));
        outState.currentRound = sqlite3_column_int(s, 3);
        outState.targetScore  = sqlite3_column_int64(s, 4);
        outState.totalScore   = sqlite3_column_int64(s, 5);
        outState.gold         = sqlite3_column_int(s, 6);
        outState.status       = colStr(s, 7);
        outState.runPhase     = colStr(s, 8);
    }

    {
        const char* sql =
            "SELECT run_card_id, card_id, IFNULL(stamp_id, 0), is_destroyed "
            "FROM run_deck_cards WHERE run_id = ?1 AND is_destroyed = 0 ORDER BY run_card_id;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runId);
        while (sqlite3_step(s) == SQLITE_ROW) {
            DbDeckCardRow row{};
            row.runCardId   = sqlite3_column_int(s, 0);
            row.cardId      = sqlite3_column_int(s, 1);
            row.stampId     = sqlite3_column_int(s, 2);
            row.isDestroyed = (sqlite3_column_int(s, 3) != 0);
            outState.deckCards.push_back(row);
        }
    }

    {
        const char* sql =
            "SELECT run_charm_id, charm_id, slot_index, scaling_bonus "
            "FROM run_charms WHERE run_id = ?1 ORDER BY slot_index;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runId);
        while (sqlite3_step(s) == SQLITE_ROW) {
            DbRunCharmRow row{};
            row.runCharmId   = sqlite3_column_int(s, 0);
            row.charmId      = sqlite3_column_int(s, 1);
            row.slotIndex    = sqlite3_column_int(s, 2);
            row.scalingBonus = sqlite3_column_int(s, 3);
            outState.charms.push_back(row);
        }
    }

    {
        const char* sql = "SELECT pattern_id, level FROM run_pattern_levels WHERE run_id = ?1;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runId);
        while (sqlite3_step(s) == SQLITE_ROW) {
            DbPatternLevelRow row{};
            row.patternId = sqlite3_column_int(s, 0);
            row.level     = sqlite3_column_int(s, 1);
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
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    int boardId = 0;
    {
        const char* sql =
            "INSERT INTO round_boards (run_id, round_number, boss_modifier, board_score, best_line_score) "
            "VALUES (?1, ?2, ?3, ?4, ?5);";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runId);
        sqlite3_bind_int(s, 2, roundNumber);
        if (bossModifier.empty()) sqlite3_bind_null(s, 3);
        else sqlite3_bind_text(s, 3, bossModifier.c_str(), static_cast<int>(bossModifier.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(s, 4, boardScore);
        sqlite3_bind_int64(s, 5, bestLineScore);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        boardId = static_cast<int>(sqlite3_last_insert_rowid(pimpl_->db));
    }

    for (int pos = 0; pos < 9; ++pos) {
        const char* sql = "INSERT INTO board_placements (board_id, grid_pos, run_card_id) VALUES (?1, ?2, ?3);";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, boardId);
        sqlite3_bind_int(s, 2, pos);
        if (grid[pos].has_value()) sqlite3_bind_int(s, 3, grid[pos]->runCardId);
        else sqlite3_bind_null(s, 3);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    for (int rcId : shatteredRunCardIds) {
        const char* sql = "UPDATE run_deck_cards SET is_destroyed = 1 WHERE run_card_id = ?1;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, rcId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    if (alchemistLedgerScalingBonus > 0) {
        const char* sql =
            "UPDATE run_charms SET scaling_bonus = ?1 "
            "WHERE run_id = ?2 AND charm_id IN (SELECT charm_id FROM charms_catalog WHERE effect_key = 'ALCHEMIST_LEDGER');";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, alchemistLedgerScalingBonus);
        sqlite3_bind_int(s, 2, runId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    {
        const char* sql = (newStatus == "ACTIVE")
            ? "UPDATE runs SET total_score = ?1, gold = ?2, status = ?3, run_phase = ?4 WHERE run_id = ?5;"
            : "UPDATE runs SET total_score = ?1, gold = ?2, status = ?3, run_phase = ?4, ended_at = datetime('now') WHERE run_id = ?5;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int64(s, 1, newTotalScore);
        sqlite3_bind_int(s, 2, newGold);
        sqlite3_bind_text(s, 3, newStatus.c_str(), static_cast<int>(newStatus.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(s, 4, newPhase.c_str(), static_cast<int>(newPhase.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int(s, 5, runId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    return tx.commit();
}

bool DatabaseManager::advanceShopToNextRound(int runId, int nextRound, int64_t nextTargetScore,
                                             std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    const char* sql =
        "UPDATE runs SET current_round = ?1, target_score = ?2, status = 'ACTIVE', run_phase = 'ROUND' "
        "WHERE run_id = ?3;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return false;
    }
    sqlite3_bind_int(s, 1, nextRound);
    sqlite3_bind_int64(s, 2, nextTargetScore);
    sqlite3_bind_int(s, 3, runId);
    if (sqlite3_step(s) != SQLITE_DONE) {
        outError = sqlite3_errmsg(pimpl_->db);
        return false;
    }
    return true;
}

bool DatabaseManager::buyCharm(int runId, int roundNum, int charmId, int cost, int slotIndex,
                               int& outRunCharmId, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->db, runId, cost, outError)) return false;

    {
        const char* sql = "INSERT INTO run_charms (run_id, charm_id, slot_index) VALUES (?1, ?2, ?3);";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runId);
        sqlite3_bind_int(s, 2, charmId);
        sqlite3_bind_int(s, 3, slotIndex);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        outRunCharmId = static_cast<int>(sqlite3_last_insert_rowid(pimpl_->db));
    }

    if (!logShopTxInTx(pimpl_->db, runId, roundNum, "BUY_CHARM", charmId, true, -cost, outError)) {
        return false;
    }
    return tx.commit();
}

bool DatabaseManager::sellCharm(int runId, int roundNum, int runCharmId, int refundGold,
                                std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    {
        const char* sql = "DELETE FROM run_charms WHERE run_charm_id = ?1 AND run_id = ?2;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runCharmId);
        sqlite3_bind_int(s, 2, runId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    if (!addGoldInTx(pimpl_->db, runId, refundGold, outError)) return false;
    if (!logShopTxInTx(pimpl_->db, runId, roundNum, "SELL_CHARM", runCharmId, true, refundGold, outError)) {
        return false;
    }
    return tx.commit();
}

bool DatabaseManager::applyStamp(int runId, int roundNum, int runCardId, int stampId, int cost,
                                 std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->db, runId, cost, outError)) return false;

    {
        const char* sql =
            "UPDATE run_deck_cards SET stamp_id = ?1 "
            "WHERE run_card_id = ?2 AND run_id = ?3 AND is_destroyed = 0;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, stampId);
        sqlite3_bind_int(s, 2, runCardId);
        sqlite3_bind_int(s, 3, runId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    if (!logShopTxInTx(pimpl_->db, runId, roundNum, "BUY_STAMP", stampId, true, -cost, outError)) {
        return false;
    }
    return tx.commit();
}

bool DatabaseManager::burnCard(int runId, int roundNum, int runCardId, int cost,
                               std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->db, runId, cost, outError)) return false;

    {
        const char* sql = "UPDATE run_deck_cards SET is_destroyed = 1 WHERE run_card_id = ?1 AND run_id = ?2;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runCardId);
        sqlite3_bind_int(s, 2, runId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    if (!logShopTxInTx(pimpl_->db, runId, roundNum, "BURN_CARD", runCardId, true, -cost, outError)) {
        return false;
    }
    return tx.commit();
}

bool DatabaseManager::mirrorCard(int runId, int roundNum, int sourceRunCardId, int cost,
                                 int& outNewRunCardId, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->db, runId, cost, outError)) return false;

    {
        const char* sql =
            "INSERT INTO run_deck_cards (run_id, card_id, stamp_id, is_destroyed) "
            "SELECT run_id, card_id, stamp_id, 0 FROM run_deck_cards "
            "WHERE run_card_id = ?1 AND run_id = ?2 AND is_destroyed = 0;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, sourceRunCardId);
        sqlite3_bind_int(s, 2, runId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        outNewRunCardId = static_cast<int>(sqlite3_last_insert_rowid(pimpl_->db));
    }

    if (!logShopTxInTx(pimpl_->db, runId, roundNum, "MIRROR_CARD", sourceRunCardId, true, -cost, outError)) {
        return false;
    }
    return tx.commit();
}

bool DatabaseManager::buyPatternTome(int runId, int roundNum, int patternId, int cost,
                                     std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->db, runId, cost, outError)) return false;

    {
        const char* sql = "UPDATE run_pattern_levels SET level = level + 1 WHERE run_id = ?1 AND pattern_id = ?2;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
        sqlite3_bind_int(s, 1, runId);
        sqlite3_bind_int(s, 2, patternId);
        if (sqlite3_step(s) != SQLITE_DONE) {
            outError = sqlite3_errmsg(pimpl_->db);
            return false;
        }
    }

    if (!logShopTxInTx(pimpl_->db, runId, roundNum, "BUY_TOME", patternId, true, -cost, outError)) {
        return false;
    }
    return tx.commit();
}

bool DatabaseManager::rerollShop(int runId, int roundNum, int cost, std::string& outError) {
    if (!pimpl_->db) { outError = "Not connected."; return false; }

    SqliteTxGuard tx(pimpl_->db, outError);
    if (!tx.ok()) return false;

    if (!deductGoldInTx(pimpl_->db, runId, cost, outError)) return false;
    if (!logShopTxInTx(pimpl_->db, runId, roundNum, "REROLL", 0, false, -cost, outError)) {
        return false;
    }
    return tx.commit();
}

std::vector<LeaderboardEntry> DatabaseManager::loadLeaderboard(int limit, std::string& outError) {
    std::vector<LeaderboardEntry> list;
    if (!pimpl_->db) { outError = "Not connected."; return list; }

    const char* sql =
        "SELECT run_id, username, total_score, round_reached, seed, status, active_charms "
        "FROM v_global_leaderboard LIMIT ?1;";
    StmtWrap s;
    if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(pimpl_->db);
        return list;
    }
    sqlite3_bind_int(s, 1, limit);
    while (sqlite3_step(s) == SQLITE_ROW) {
        LeaderboardEntry row{};
        row.runId        = sqlite3_column_int(s, 0);
        row.username     = colStr(s, 1);
        row.totalScore   = sqlite3_column_int64(s, 2);
        row.roundReached = sqlite3_column_int(s, 3);
        row.seed         = static_cast<uint64_t>(sqlite3_column_int64(s, 4));
        row.status       = colStr(s, 5);
        row.activeCharms = sqlite3_column_int(s, 6);
        list.push_back(row);
    }
    return list;
}

RunBuildDetails DatabaseManager::loadRunBuildDetails(int runId, std::string& outError) {
    RunBuildDetails details;
    if (!pimpl_->db) { outError = "Not connected."; return details; }

    {
        const char* sql =
            "SELECT cc.name, rc.scaling_bonus "
            "FROM run_charms rc JOIN charms_catalog cc ON rc.charm_id = cc.charm_id "
            "WHERE rc.run_id = ?1 ORDER BY rc.slot_index;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(s, 1, runId);
            while (sqlite3_step(s) == SQLITE_ROW) {
                details.charms.push_back({colStr(s, 0), sqlite3_column_int(s, 1)});
            }
        }
    }

    {
        const char* sql =
            "SELECT pc.name, rpl.level "
            "FROM run_pattern_levels rpl JOIN patterns_catalog pc ON rpl.pattern_id = pc.pattern_id "
            "WHERE rpl.run_id = ?1 AND rpl.level > 1 ORDER BY rpl.level DESC;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(s, 1, runId);
            while (sqlite3_step(s) == SQLITE_ROW) {
                details.patternLevels.emplace_back(colStr(s, 0), sqlite3_column_int(s, 1));
            }
        }
    }

    {
        const char* sql =
            "SELECT round_number, board_score, best_line_score, IFNULL(boss_modifier, '') "
            "FROM round_boards WHERE run_id = ?1 ORDER BY round_number;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(s, 1, runId);
            while (sqlite3_step(s) == SQLITE_ROW) {
                RunBoardSummary b{};
                b.roundNumber   = sqlite3_column_int(s, 0);
                b.boardScore    = sqlite3_column_int64(s, 1);
                b.bestLineScore = sqlite3_column_int64(s, 2);
                b.bossModifier  = colStr(s, 3);
                details.boards.push_back(b);
            }
        }
    }

    outError.clear();
    return details;
}

PlayerAnalytics DatabaseManager::loadPlayerAnalytics(int playerId, std::string& outError) {
    PlayerAnalytics a;
    if (!pimpl_->db) { outError = "Not connected."; return a; }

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
            "WHERE p.player_id = ?1 "
            "GROUP BY p.player_id, p.username, p.high_score, p.total_wins;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) != SQLITE_OK) {
            outError = sqlite3_errmsg(pimpl_->db);
            return a;
        }
        sqlite3_bind_int(s, 1, playerId);
        if (sqlite3_step(s) == SQLITE_ROW) {
            a.username       = colStr(s, 0);
            a.highScore      = sqlite3_column_int64(s, 1);
            a.totalWins      = sqlite3_column_int(s, 2);
            a.totalRuns      = sqlite3_column_int(s, 3);
            a.avgBoardScore  = sqlite3_column_double(s, 4);
            a.totalGoldSpent = sqlite3_column_int64(s, 5);
        }
    }

    {
        const char* sql =
            "SELECT cc.name, COUNT(*) AS buy_count "
            "FROM shop_transactions st "
            "JOIN runs r ON st.run_id = r.run_id "
            "JOIN charms_catalog cc ON st.reference_id = cc.charm_id "
            "WHERE r.player_id = ?1 AND st.action_type = 'BUY_CHARM' "
            "GROUP BY cc.charm_id, cc.name "
            "HAVING COUNT(*) >= 1 "
            "ORDER BY buy_count DESC LIMIT 1;";
        StmtWrap s;
        if (sqlite3_prepare_v2(pimpl_->db, sql, -1, &s.stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(s, 1, playerId);
            if (sqlite3_step(s) == SQLITE_ROW) {
                a.favoriteCharm      = colStr(s, 0);
                a.favoriteCharmCount = sqlite3_column_int(s, 1);
            }
        }
    }

    return a;
}

} // namespace ga