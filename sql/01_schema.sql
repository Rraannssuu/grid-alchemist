CREATE DATABASE IF NOT EXISTS grid_alchemist
    CHARACTER SET utf8mb4
    COLLATE utf8mb4_unicode_ci;

USE grid_alchemist;

SET FOREIGN_KEY_CHECKS = 0;
DROP VIEW IF EXISTS v_global_leaderboard;
DROP PROCEDURE IF EXISTS sp_init_run;
DROP TRIGGER IF EXISTS trg_limit_charms;
DROP TRIGGER IF EXISTS trg_after_run_finish;

DROP TABLE IF EXISTS shop_transactions;
DROP TABLE IF EXISTS board_placements;
DROP TABLE IF EXISTS round_boards;
DROP TABLE IF EXISTS run_pattern_levels;
DROP TABLE IF EXISTS run_charms;
DROP TABLE IF EXISTS run_deck_cards;
DROP TABLE IF EXISTS runs;
DROP TABLE IF EXISTS players;
DROP TABLE IF EXISTS patterns_catalog;
DROP TABLE IF EXISTS stamps_catalog;
DROP TABLE IF EXISTS charms_catalog;
DROP TABLE IF EXISTS cards_catalog;
SET FOREIGN_KEY_CHECKS = 1;

-- ============================================================
-- 1. STATIC CATALOG TABLES
-- ============================================================

CREATE TABLE cards_catalog (
    card_id     INT AUTO_INCREMENT PRIMARY KEY,
    suit        ENUM('SPADES', 'HEARTS', 'DIAMONDS', 'CLUBS') NOT NULL,
    rank_name   VARCHAR(4) NOT NULL,
    rank_order  TINYINT UNSIGNED NOT NULL,
    point_value TINYINT UNSIGNED NOT NULL,
    UNIQUE KEY uq_card (suit, rank_order)
) ENGINE=InnoDB;

CREATE TABLE charms_catalog (
    charm_id    INT AUTO_INCREMENT PRIMARY KEY,
    name        VARCHAR(64) NOT NULL,
    description VARCHAR(255) NOT NULL,
    cost        INT NOT NULL,
    effect_key  VARCHAR(48) NOT NULL UNIQUE
) ENGINE=InnoDB;

CREATE TABLE stamps_catalog (
    stamp_id    INT AUTO_INCREMENT PRIMARY KEY,
    name        VARCHAR(64) NOT NULL,
    description VARCHAR(255) NOT NULL,
    cost        INT NOT NULL,
    effect_key  VARCHAR(48) NOT NULL UNIQUE
) ENGINE=InnoDB;

CREATE TABLE patterns_catalog (
    pattern_id  INT AUTO_INCREMENT PRIMARY KEY,
    pattern_key VARCHAR(32) NOT NULL UNIQUE,
    name        VARCHAR(64) NOT NULL,
    base_chips  INT NOT NULL,
    base_mult   INT NOT NULL
) ENGINE=InnoDB;

-- ============================================================
-- 2. DYNAMIC PLAYER & RUN STATE TABLES
-- ============================================================

CREATE TABLE players (
    player_id     INT AUTO_INCREMENT PRIMARY KEY,
    username      VARCHAR(32) NOT NULL UNIQUE,
    password_hash VARCHAR(255) NOT NULL,
    high_score    BIGINT UNSIGNED NOT NULL DEFAULT 0,
    total_wins    INT UNSIGNED NOT NULL DEFAULT 0,
    created_at    TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB;

CREATE TABLE runs (
    run_id        INT AUTO_INCREMENT PRIMARY KEY,
    player_id     INT NOT NULL,
    seed          BIGINT UNSIGNED NOT NULL,
    current_round TINYINT UNSIGNED NOT NULL DEFAULT 1,
    target_score  BIGINT UNSIGNED NOT NULL DEFAULT 300,
    total_score   BIGINT UNSIGNED NOT NULL DEFAULT 0,
    gold          INT NOT NULL DEFAULT 0,
    status        ENUM('ACTIVE', 'WON', 'LOST') NOT NULL DEFAULT 'ACTIVE',
    run_phase     ENUM('ROUND', 'SHOP') NOT NULL DEFAULT 'ROUND',
    started_at    TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
    ended_at      TIMESTAMP NULL DEFAULT NULL,
    CONSTRAINT fk_runs_player FOREIGN KEY (player_id) REFERENCES players(player_id) ON DELETE CASCADE,
    INDEX idx_runs_status_score (status, total_score DESC)
) ENGINE=InnoDB;

CREATE TABLE run_deck_cards (
    run_card_id  INT AUTO_INCREMENT PRIMARY KEY,
    run_id       INT NOT NULL,
    card_id      INT NOT NULL,
    stamp_id     INT NULL DEFAULT NULL,
    is_destroyed BOOLEAN NOT NULL DEFAULT FALSE,
    CONSTRAINT fk_deck_run   FOREIGN KEY (run_id)   REFERENCES runs(run_id)             ON DELETE CASCADE,
    CONSTRAINT fk_deck_card  FOREIGN KEY (card_id)  REFERENCES cards_catalog(card_id),
    CONSTRAINT fk_deck_stamp FOREIGN KEY (stamp_id) REFERENCES stamps_catalog(stamp_id),
    INDEX idx_deck_run (run_id, is_destroyed)
) ENGINE=InnoDB;

CREATE TABLE run_charms (
    run_charm_id  INT AUTO_INCREMENT PRIMARY KEY,
    run_id        INT NOT NULL,
    charm_id      INT NOT NULL,
    slot_index    TINYINT UNSIGNED NOT NULL,
    scaling_bonus INT NOT NULL DEFAULT 0,
    CONSTRAINT chk_charm_slot CHECK (slot_index BETWEEN 0 AND 4),
    UNIQUE KEY uq_run_charm_slot (run_id, slot_index),
    CONSTRAINT fk_runcharm_run   FOREIGN KEY (run_id)   REFERENCES runs(run_id)           ON DELETE CASCADE,
    CONSTRAINT fk_runcharm_charm FOREIGN KEY (charm_id) REFERENCES charms_catalog(charm_id)
) ENGINE=InnoDB;

CREATE TABLE run_pattern_levels (
    run_id     INT NOT NULL,
    pattern_id INT NOT NULL,
    level      INT UNSIGNED NOT NULL DEFAULT 1,
    PRIMARY KEY (run_id, pattern_id),
    CONSTRAINT fk_runpat_run     FOREIGN KEY (run_id)     REFERENCES runs(run_id)              ON DELETE CASCADE,
    CONSTRAINT fk_runpat_pattern FOREIGN KEY (pattern_id) REFERENCES patterns_catalog(pattern_id)
) ENGINE=InnoDB;

-- ============================================================
-- 3. AUDITING, REPLAYS & ANALYTICS TABLES
-- ============================================================

CREATE TABLE round_boards (
    board_id        INT AUTO_INCREMENT PRIMARY KEY,
    run_id          INT NOT NULL,
    round_number    TINYINT UNSIGNED NOT NULL,
    boss_modifier   VARCHAR(32) NULL DEFAULT NULL,
    board_score     BIGINT UNSIGNED NOT NULL,
    best_line_score BIGINT UNSIGNED NOT NULL,
    created_at      TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uq_run_round (run_id, round_number),
    CONSTRAINT fk_board_run FOREIGN KEY (run_id) REFERENCES runs(run_id) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE board_placements (
    board_id    INT NOT NULL,
    grid_pos    TINYINT UNSIGNED NOT NULL,
    run_card_id INT NULL DEFAULT NULL, -- NULL if blocked by Stone Tile boss
    PRIMARY KEY (board_id, grid_pos),
    CONSTRAINT chk_grid_pos CHECK (grid_pos BETWEEN 0 AND 8),
    CONSTRAINT fk_place_board FOREIGN KEY (board_id)    REFERENCES round_boards(board_id)     ON DELETE CASCADE,
    CONSTRAINT fk_place_card  FOREIGN KEY (run_card_id) REFERENCES run_deck_cards(run_card_id)
) ENGINE=InnoDB;

CREATE TABLE shop_transactions (
    tx_id        INT AUTO_INCREMENT PRIMARY KEY,
    run_id       INT NOT NULL,
    round_number TINYINT UNSIGNED NOT NULL,
    action_type  ENUM('BUY_CHARM', 'SELL_CHARM', 'BUY_STAMP', 'BURN_CARD', 'MIRROR_CARD', 'BUY_TOME', 'REROLL') NOT NULL,
    reference_id INT NULL DEFAULT NULL,
    gold_delta   INT NOT NULL,
    created_at   TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
    CONSTRAINT fk_tx_run FOREIGN KEY (run_id) REFERENCES runs(run_id) ON DELETE CASCADE,
    INDEX idx_tx_run_action (run_id, action_type)
) ENGINE=InnoDB;

-- ============================================================
-- 4. SEED DATA (52 Cards, Charms, Stamps, Patterns)
-- ============================================================

INSERT INTO cards_catalog (suit, rank_name, rank_order, point_value)
SELECT s.suit, r.rank_name, r.rank_order, r.point_value
FROM (
    SELECT 'SPADES'   AS suit UNION ALL
    SELECT 'HEARTS'   UNION ALL
    SELECT 'DIAMONDS' UNION ALL
    SELECT 'CLUBS'
) s
CROSS JOIN (
    SELECT 'A'  AS rank_name,  1 AS rank_order,  1 AS point_value UNION ALL
    SELECT '2',  2,  2 UNION ALL
    SELECT '3',  3,  3 UNION ALL
    SELECT '4',  4,  4 UNION ALL
    SELECT '5',  5,  5 UNION ALL
    SELECT '6',  6,  6 UNION ALL
    SELECT '7',  7,  7 UNION ALL
    SELECT '8',  8,  8 UNION ALL
    SELECT '9',  9,  9 UNION ALL
    SELECT '10', 10, 10 UNION ALL
    SELECT 'J',  11, 10 UNION ALL
    SELECT 'Q',  12, 10 UNION ALL
    SELECT 'K',  13, 10
) r;

INSERT INTO charms_catalog (name, description, cost, effect_key) VALUES
('Cornerstone',       'Cards in corner slots (0,2,6,8) add their Chips twice.',                    6,  'CORNERSTONE'),
('Center of Gravity', 'Card in Center slot (4) counts as Wild Suit for Flushes.',                  8,  'CENTER_WILD'),
('Twin Suns',         'Hearts and Diamonds count as the same Suit.',                               7,  'TWIN_SUNS'),
('Shadow Pact',       'Spades and Clubs count as the same Suit.',                                  7,  'SHADOW_PACT'),
('Oddity',            'Odd rank_order cards grant +2 Mult per line they score in.',                5,  'ODDITY'),
('Even Keel',         'Even rank_order cards grant +25 Chips per line they score in.',             5,  'EVEN_KEEL'),
('Alchemist Ledger',  'Permanently gains +10 Chips whenever Alchemy 15 or 21 triggers.',           9,  'ALCHEMIST_LEDGER'),
('Echo Chamber',      'All Horizontal Rows re-trigger their patterns a second time.',             10,  'ECHO_CHAMBER'),
('Golden Ratio',      'Earn +$1 at end of round for every Run triggered on the board.',             6,  'GOLDEN_RATIO'),
('Minimalist',        'Gain x2 Mult on every line if deck has 40 or fewer cards.',                 8,  'MINIMALIST');

INSERT INTO stamps_catalog (name, description, cost, effect_key) VALUES
('Gold Stamp',  'Immediately grants +$3 when placed on the grid.',                                 4, 'GOLD_STAMP'),
('Echo Stamp',  'Card Chips & Stamp effects trigger twice on every line.',                         6, 'ECHO_STAMP'),
('Prism Stamp', 'Multiplies line score by x1.5 (25% chance to shatter after round).',              7, 'PRISM_STAMP'),
('Wild Stamp',  'Card counts as all 4 Suits for Flushes.',                                         6, 'WILD_STAMP'),
('Zero Stamp',  'Sets point_value = 0 and adds +60 Chips.',                                        5, 'ZERO_STAMP');

INSERT INTO patterns_catalog (pattern_key, name, base_chips, base_mult) VALUES
('PAIR',        'Pair',        15, 1),
('COLOR_WAVE',  'Color Wave',  20, 1),
('ALCHEMY_15',  'Alchemy 15',  35, 2),
('FLUSH',       'Flush',       40, 2),
('ALCHEMY_21',  'Alchemy 21',  45, 3),
('RUN',         'Run',         50, 3),
('ORDERED_RUN', 'Ordered Run', 50, 6),
('TRIPS',       'Trips',       80, 4);

-- ============================================================
-- 5. STORED PROCEDURES, TRIGGERS & VIEWS
-- ============================================================

DELIMITER //

CREATE PROCEDURE sp_init_run(
    IN  p_player_id INT,
    IN  p_seed      BIGINT UNSIGNED,
    OUT p_run_id    INT
)
BEGIN
    DECLARE EXIT HANDLER FOR SQLEXCEPTION
    BEGIN
        ROLLBACK;
        RESIGNAL;
    END;

    START TRANSACTION;

    INSERT INTO runs (player_id, seed, current_round, target_score, total_score, gold, status, run_phase)
    VALUES (p_player_id, p_seed, 1, 300, 0, 0, 'ACTIVE', 'ROUND');

    SET p_run_id = LAST_INSERT_ID();

    INSERT INTO run_deck_cards (run_id, card_id, stamp_id, is_destroyed)
    SELECT p_run_id, card_id, NULL, FALSE
    FROM cards_catalog
    ORDER BY card_id;

    INSERT INTO run_pattern_levels (run_id, pattern_id, level)
    SELECT p_run_id, pattern_id, 1
    FROM patterns_catalog;

    COMMIT;
END //

CREATE TRIGGER trg_limit_charms
BEFORE INSERT ON run_charms
FOR EACH ROW
BEGIN
    DECLARE v_charm_count INT;
    SELECT COUNT(*) INTO v_charm_count
    FROM run_charms
    WHERE run_id = NEW.run_id;

    IF v_charm_count >= 5 THEN
        SIGNAL SQLSTATE '45000'
            SET MESSAGE_TEXT = 'Maximum of 5 active charms allowed per run.';
    END IF;
END //

CREATE TRIGGER trg_after_run_finish
AFTER UPDATE ON runs
FOR EACH ROW
BEGIN
    IF OLD.status = 'ACTIVE' AND NEW.status IN ('WON', 'LOST') THEN
        UPDATE players
        SET high_score = GREATEST(high_score, NEW.total_score),
            total_wins = total_wins + IF(NEW.status = 'WON', 1, 0)
        WHERE player_id = NEW.player_id;
    END IF;
END //

DELIMITER ;

CREATE VIEW v_global_leaderboard AS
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