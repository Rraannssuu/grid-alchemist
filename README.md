<img src="assets/icons/icon.svg" alt="Grid Alchemist Icon" width="128" />
<div align="center">
# GRID ALCHEMIST

**A 3×3 Spatial Roguelike Deckbuilder Powered by C++17, Raylib & MariaDB / SQLite**

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=for-the-badge&logo=cplusplus)
![Raylib](https://img.shields.io/badge/Raylib-5%2F6-black?style=for-the-badge&logo=raylib)
![MariaDB](https://img.shields.io/badge/MariaDB-3NF%20ACID-003545?style=for-the-badge&logo=mariadb)
![SQLite](https://img.shields.io/badge/SQLite-Portable-003B57?style=for-the-badge&logo=sqlite)
![CMake](https://img.shields.io/badge/CMake-Ninja-064F8C?style=for-the-badge&logo=cmake)

*Place cards onto an arcane 3×3 transmutation grid to forge overlapping Row, Column, and Diagonal combos—then bend the rules with passive Charms, card Stamps, Scrolls, and Pattern Tomes.*

</div>

---

## Overview

**Grid Alchemist** is a single-player roguelike deckbuilder played with a standard 52-card deck on a **3×3 spatial board**. Rather than competing against an opponent or playing traditional Poker hands, every card placement feeds into up to **4 intersecting lines simultaneously**—turning corners (`3×` lines) and the center tile (`4×` lines) into high-stakes combo engines.

Built as an **Advanced Database Systems (ADS)** project, every persistent element—player accounts, mid-run saves, mutated deck instances, equipped charms, shop audit logs, turn-by-turn board placements, and global leaderboards—is backed by a normalized **12-table 3NF schema** with **stored procedures, triggers, views, and ACID transactions** (with an embedded **SQLite** toggle for portable offline & Windows builds).

---

## Key Features

### Gameplay & Roguelike Progression
* **3×3 Spatial Grid & 8 Scoring Lines:** 3 Rows, 3 Columns, and 2 Diagonals resolve sequentially in an animated Score Cascade.
* **Stackable Patterns:** A single 3-card line can trigger multiple patterns at once (`Pair`, `Color Wave`, `Alchemy 15`, `Flush`, `Alchemy 21`, `Run`, `Ordered Run`, `Trips`).
* **The Alchemist's Shop:** Spend Gold between rounds on up to **5 Passive Charms**, permanent **Card Stamps** (`Gold`, `Echo`, `Prism`, `Wild`, `Zero`), **Burn / Mirror Scrolls**, and **Pattern Tomes**.
* **Boss Rounds & Endless Mode:** Every 3rd round introduces a seeded Boss Curse (*The Broken Compass*, *The Cursed Center*, *Royalty Ban*, *Monochrome Curse*, *Heavy Tax*). Clear Round 9 to win or push into Endless Mode (`Round 10+`).
* **Daily Seed Challenges:** Deterministic `std::mt19937_64` seeded runs let every player compete on the exact same deck shuffle and shop rolls.

### Presentation & Feel
* **Tactile Faux-3D Cards:** Drag-and-drop or click-to-place cards with velocity sway, cursor-tracked 3D tilt, specular sheen, Deck-to-Hand flip deals, and fly-away Discard animations.
* **PixelFX & Procedural Juice:** Custom `pixelfx` sprite-sheet bursts (`magic_circle`, `mana_burst`, `frost_nova`, `coin_collect`, `spawn_portal`, `confetti`), floating score popups, camera shake, and a synthesized retro SFX engine.
* **Dynamic Soundtrack:** Seamless crossfading across menu, normal battle, boss battle, shop, victory, and defeat themes.
* **Interactive Guided Tutorial:** New accounts are greeted by **Azrah, Keeper of the Grid**, walking players hands-on through placement, pattern stacking, discarding, cascades, and shop mechanics.
* **Resolution-Independent Scaling:** Responsive virtual canvas fits `16:9`, `16:10`, `21:9`, and `4:3` displays cleanly with zero black bars and zero sprite distortion.

---

## Scoring & Patterns

Each card has a **Point Value** (`A = 1`, `2–10 = Face Value`, `J/Q/K = 10`) and a **Rank Order** (`A = 1 ... K = 13`). For each of the 8 lines:

$$\text{Line Score} = (\text{Card Values} + \sum \text{Pattern Chips} + \text{Charm Chips}) \times (1 + \sum \text{Pattern Mults} + \text{Charm Mults}) \times \prod \text{Multipliers}$$

| Pattern | Condition (3 Cards in a Line) | Base Chips | Base Mult |
| :--- | :--- | :---: | :---: |
| **Pair** | Exactly 2 cards share `rank_order` | `+15` | `+1` |
| **Color Wave** | All Red, All Black, or Alternating (`R-B-R` / `B-R-B`) | `+20` | `+1` |
| **Alchemy 15** | Sum of `point_value` equals **15** | `+35` | `+2` |
| **Flush** | All 3 cards share an effective suit | `+40` | `+2` |
| **Alchemy 21** | Sum of `point_value` equals **21** | `+45` | `+3` |
| **Run** | 3 consecutive `rank_order` values (any order) | `+50` | `+3` |
| **Ordered Run** | 3 consecutive values in exact ascending/descending order | `+50` | **`+6`** |
| **Trips** | All 3 cards share `rank_order` | `+80` | `+4` |

*(Each Pattern Tome level adds `+20 Base Chips` and `+1 Base Mult` to that pattern for the rest of the run.)*

---

## Database Architecture

The persistence layer is isolated via the **Pimpl pattern** (`DatabaseManager.hpp`), allowing seamless switching between **MariaDB (`libmariadb`)** and **SQLite** at compile time without touching game logic.

### Normalized Schema (12 Tables in 3NF)
* **Static Catalogs:** `cards_catalog`, `charms_catalog`, `stamps_catalog`, `patterns_catalog`
* **Dynamic Run State:** `players`, `runs`, `run_deck_cards`, `run_charms`, `run_pattern_levels`
* **Auditing & Replays:** `round_boards`, `board_placements`, `shop_transactions`

### Key Database Features
* **Stored Procedure (`sp_init_run`):** Atomically creates a run, clones 52 cards into `run_deck_cards`, and initializes all 8 pattern levels in a single transaction.
* **Triggers:**
  * `trg_limit_charms`: Enforces the 5-charm maximum per run at the database layer.
  * `trg_after_run_finish`: Automatically updates `players.high_score` and `players.total_wins` when a run transitions from `ACTIVE` to `WON` or `LOST`.
* **ACID Shop Transactions:** Every purchase, sale, stamp, burn, mirror, tome upgrade, and reroll runs inside `START TRANSACTION` / `COMMIT` / `ROLLBACK` and appends an immutable audit record to `shop_transactions`.
* **Analytical Views & Queries:** `v_global_leaderboard` powers the Build Inspector, while the Player Analytics screen aggregates average board scores, total gold spent, and favorite charms via `JOIN`, `GROUP BY`, and `HAVING`.
* **Security:** Parameterized prepared statements (`MYSQL_STMT` / `sqlite3_stmt`) and per-user salted SHA-256 password hashing.

---

## Project Structure

```text
grid-alchemist/
├── assets/
│   ├── cards/           # 15x6 pixel-art card sprite sheet
│   ├── fonts/           # upheavtt.ttf
│   ├── icons/           # Azrah portrait (azzrah.png)
│   ├── sounds/          # Dynamic OST (.mp3 / .ogg)
│   └── vfx/             # Exported pixelfx sprite sheets & JSON metadata
├── cmake/
│   └── mingw-w64-x86_64.cmake
├── scripts/
│   └── export_vfx.sh    # Automated pixelfx sheet renderer
├── sql/
│   └── 01_schema.sql    # MariaDB DDL, seed data, procedure, triggers & view
├── src/
│   ├── core/            # Evaluator, GameSession, Hash, Types
│   ├── db/              # DatabaseManager (MariaDB) & DatabaseManager_sqlite
│   ├── ui/              # CardAtlas, ShopScreen, LeaderboardScreen, TutorialScreen, VfxManager, SoundEffects
│   └── main.cpp         # State machine & responsive render loop
├── third_party/         # Bundled sqlite3 amalgamation & raylib (for MinGW cross-build)
└── CMakeLists.txt
```

---

## Build & Run

### 1. Linux (Arch / CachyOS) with MariaDB (ADS Mode)

Install dependencies:
```bash
sudo pacman -S base-devel cmake ninja raylib mariadb mariadb-libs pkgconf
```

Initialize MariaDB (if fresh install), load the schema, and create the dev user:
```bash
sudo mariadb-install-db --user=mysql --basedir=/usr --datadir=/var/lib/mysql
sudo systemctl enable --now mariadb

sudo mariadb < sql/01_schema.sql
sudo mariadb -e "
CREATE USER IF NOT EXISTS 'alchemist'@'127.0.0.1' IDENTIFIED BY 'alchemist_dev';
GRANT ALL PRIVILEGES ON grid_alchemist.* TO 'alchemist'@'127.0.0.1';
FLUSH PRIVILEGES;
"
```

Build and run:
```bash
cmake -B build -G Ninja
cmake --build build
./build/GridAlchemist
```

### 2. Linux with Embedded SQLite (Zero-Setup Offline Mode)

```bash
cmake -B build-sqlite -G Ninja -DUSE_SQLITE=ON
cmake --build build-sqlite
./build-sqlite/GridAlchemist
```

### 3. Cross-Compile Standalone Windows `.exe` from Linux

```bash
sudo pacman -S mingw-w64-gcc
cmake -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake
cmake --build build-win -j$(nproc)

mkdir -p dist/GridAlchemist-Win64
cp build-win/GridAlchemist.exe dist/GridAlchemist-Win64/
cp -r assets dist/GridAlchemist-Win64/
```
*(Produces a fully self-contained `GridAlchemist.exe` with statically linked Raylib, SQLite, and C++ runtime—no external DLLs required.)*

---

## Controls

| Action | Input |
| :--- | :--- |
| **Place Card** | Drag & Drop from hand onto a 3×3 slot *(or Left-Click card → Left-Click slot)* |
| **Mark for Discard** | Right-Click hand cards *(or toggle **Mark Discard** for touch/trackpad)* |
| **Inspect Charms / Wares** | Hover cursor over any equipped Charm or Shop Pedestal |
| **Skip Score Cascade** | `Space` or `Left-Click` |
| **Toggle Audio Mute** | `M` |
| **Toggle Fullscreen** | `F11` |

---

## Credits & Assets

* **Framework:** [Raylib](https://www.raylib.com/)
* **VFX:** [patch-gg/pixelfx](https://github.com/patch-gg/pixelfx) (MIT)
* **Font:** Upheaval TT (`upheavtt.ttf`)
* **Databases:** [MariaDB](https://mariadb.org/) & [SQLite](https://www.sqlite.org/)
