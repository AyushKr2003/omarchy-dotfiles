# MariaDB Commands & Help Guide (Local Setup)

> **System:** Omarchy Linux · **Server:** `13.1.2-MariaDB` (`mariadb.service`)  
> **Port:** `3306` (`0.0.0.0:3306`) · **Unix Socket:** `/run/mysqld/mysqld.sock` · **Data Dir:** `/var/lib/mysql/`  
> **Project DB & `.env` Credentials:** See [PROJECTS_ENV_AND_MARIADB_INVENTORY.md](./PROJECTS_ENV_AND_MARIADB_INVENTORY.md)

---

## Table of Contents

1. [Connecting to MariaDB](#1-connecting-to-mariadb)
2. [How to Create a New Database (+ User & Permissions)](#2-how-to-create-a-new-database--user--permissions)
3. [How to Update / Reset a DB Password You Forgot](#3-how-to-update--reset-a-db-password-you-forgot)
4. [How to Dump (Export) SQL from a Database](#4-how-to-dump-export-sql-from-a-database)
5. [How to Fill a New or Existing Database with a SQL Dump](#5-how-to-fill-a-new-or-existing-database-with-a-sql-dump)
6. [How to See Different Tables & Columns in a Database](#6-how-to-see-different-tables--columns-in-a-database)
7. [How to Run SQL Queries Inside a Database](#7-how-to-run-sql-queries-inside-a-database)
8. [Interactive Commands Inside the `mariadb` Shell (`MariaDB [...]>` )](#8-interactive-commands-inside-the-mariadb-shell-mariadb-)
9. [Service Management (`systemd`) & Logs](#9-service-management-systemd--logs)
10. [Debugging, Locks & Maintenance](#10-debugging-locks--maintenance)
11. [Laravel & Prisma Quick Commands](#11-laravel--prisma-quick-commands)
12. [Common Errors & Fixes on This Machine](#12-common-errors--fixes-on-this-machine)

---

## 1. Connecting to MariaDB

### Local CLI Access

```bash
# 1. Connect as your OS user 'shadow' (passwordless unix_socket)
#    Note: only sees DBs granted to 'shadow'@'localhost' and PUBLIC ('test', 'test_%')
mariadb

# 2. Connect directly into a database as 'shadow'
mariadb test_fixly_v2

# 3. Connect as MariaDB root/admin (sees ALL DBs and ALL users; prompts for sudo password)
sudo mariadb

# 4. Connect as a specific project user over TCP (127.0.0.1:3306)
mariadb -h 127.0.0.1 -P 3306 -u <username> -p'<password>' <database_name>

# 5. Connect and prompt interactively for password (doesn't save password in shell history)
mariadb -h 127.0.0.1 -P 3306 -u <username> -p <database_name>
```

### Remote Server Access (Hostinger / Cloud)

```bash
# Hostinger
mariadb -h srv1276.hstgr.io -P 3306 -u <username> -p'<password>' <database_name>

# Cloud DB requiring TLS (e.g. Layerbase)
mariadb -h <host> -P <port> -u <username> -p'<password>' --ssl <database_name>
```

> **Local Connection Gotchas on This Machine:**
> - **`shadow` works ONLY via Unix socket (`localhost`), NOT TCP (`127.0.0.1`).** If a project `.env` has `DB_HOST=127.0.0.1` with `DB_USERNAME=shadow`, change it to `DB_HOST=localhost` + `DB_SOCKET=/run/mysqld/mysqld.sock`, or use a password user created for `'user'@'127.0.0.1'`.
> - **URL-encode special characters in `.env` `DATABASE_URL`:** `@` -> `%40`, `!` -> `%21`, `#` -> `%23`, `/` -> `%2F`, `$` -> `%24`.

---

## 2. How to Create a New Database (+ User & Permissions)

### Option A: Quick Empty Database (CLI access as `shadow` or `root`)

```bash
sudo mariadb -e "CREATE DATABASE IF NOT EXISTS my_new_db CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci; GRANT ALL PRIVILEGES ON my_new_db.* TO 'shadow'@'localhost'; FLUSH PRIVILEGES;"
```

### Option B: Full Project Setup (Database + Dedicated User + Shadow DB)

Run `sudo mariadb` to enter the admin prompt, then run:

```sql
-- 1. Create the main database (utf8mb4 supports emojis and all Unicode)
CREATE DATABASE IF NOT EXISTS myapp_db
  CHARACTER SET utf8mb4
  COLLATE utf8mb4_unicode_ci;

-- 2. (Optional, for Prisma `migrate dev`) Create a shadow database
CREATE DATABASE IF NOT EXISTS myapp_db_shadow
  CHARACTER SET utf8mb4
  COLLATE utf8mb4_unicode_ci;

-- 3. Create the app user for BOTH 'localhost' (socket) and '127.0.0.1' (TCP)
CREATE USER IF NOT EXISTS 'myapp_user'@'localhost' IDENTIFIED BY 'StrongPass@2026';
CREATE USER IF NOT EXISTS 'myapp_user'@'127.0.0.1' IDENTIFIED BY 'StrongPass@2026';

-- 4. Grant privileges on the main database (and shadow DB if created)
GRANT ALL PRIVILEGES ON myapp_db.* TO 'myapp_user'@'localhost';
GRANT ALL PRIVILEGES ON myapp_db.* TO 'myapp_user'@'127.0.0.1';
GRANT ALL PRIVILEGES ON myapp_db_shadow.* TO 'myapp_user'@'localhost';
GRANT ALL PRIVILEGES ON myapp_db_shadow.* TO 'myapp_user'@'127.0.0.1';

-- 5. (Optional) Grant 'shadow' access so you can run `mariadb myapp_db` without sudo
GRANT ALL PRIVILEGES ON myapp_db.* TO 'shadow'@'localhost';

-- 6. Reload privileges
FLUSH PRIVILEGES;
```

### Test the New User & Add to `.env`

```bash
mariadb -h 127.0.0.1 -P 3306 -u myapp_user -p'StrongPass@2026' myapp_db -e "SELECT CURRENT_USER(), DATABASE();"
```

**Laravel `.env`:**
```env
DB_CONNECTION=mysql
DB_HOST=127.0.0.1
DB_PORT=3306
DB_DATABASE=myapp_db
DB_USERNAME=myapp_user
DB_PASSWORD="StrongPass@2026"
```

**Node / Prisma `.env`:** *(remember `@` -> `%40` in URL)*
```env
DATABASE_URL="mysql://myapp_user:StrongPass%402026@127.0.0.1:3306/myapp_db"
SHADOW_DATABASE_URL="mysql://myapp_user:StrongPass%402026@127.0.0.1:3306/myapp_db_shadow"
```

---

## 3. How to Update / Reset a DB Password You Forgot

Because you have OS admin access via `sudo mariadb`, you **do not need the old password** to reset any local MariaDB user's password.

### Step 1: Check the Exact `User` and `Host` Entries

In MariaDB, `'myuser'@'localhost'`, `'myuser'@'127.0.0.1'`, and `'myuser'@'%'` are **separate user rows** and can each have their own password! Always check all hosts for that username first:

```bash
sudo mariadb -e "SELECT User, Host, plugin, IF(authentication_string='', '(empty)', 'SET') AS pwd_status FROM mysql.user ORDER BY User, Host;"
```

To check which user owns a specific database:

```bash
sudo mariadb -e "SELECT Host, Db, User FROM mysql.db WHERE Db LIKE '%fixly%';"
```

### Step 2: Reset the Password for Every Matching Host

Enter `sudo mariadb` (or pass `-e "..."`) and update **every** host row that exists for that user:

```sql
-- Example: resetting password for 'fixly' across all its host rows ('localhost', '127.0.0.1', '%')
ALTER USER 'fixly'@'localhost' IDENTIFIED BY 'NewLocalPass@2026';
ALTER USER 'fixly'@'127.0.0.1' IDENTIFIED BY 'NewLocalPass@2026';
ALTER USER 'fixly'@'%' IDENTIFIED BY 'NewLocalPass@2026';
FLUSH PRIVILEGES;
```

*(If a user only exists on `'127.0.0.1'` — like `'u516064072_hardwaremart'@'127.0.0.1'` — only run `ALTER USER` for that host, or create `'u516064072_hardwaremart'@'localhost'` too with the same privileges if needed.)*

### Step 3: If You Also Forgot What `plugin` Was Used

If an account used `unix_socket` and you want to switch it to a password login (NOT recommended for `shadow` or `root`, only for app users):

```sql
ALTER USER 'myapp_user'@'127.0.0.1' IDENTIFIED VIA mysql_native_password USING PASSWORD('NewPass@2026');
FLUSH PRIVILEGES;
```

### Step 4: Verify the New Password & Update `.env`

```bash
mariadb -h 127.0.0.1 -P 3306 -u fixly -p'NewLocalPass@2026' fixly -e "SELECT CURRENT_USER(), DATABASE();"
```

Then update `DB_PASSWORD` or `DATABASE_URL` in your project's `.env` file!

---

## 4. How to Dump (Export) SQL from a Database

Use `mariadb-dump` (modern replacement for `mysqldump`, both exist in `/usr/bin/`):

```bash
# 1. Dump a local database as root (works on ANY local DB without needing its user password)
sudo mariadb-dump --single-transaction --routines --triggers <db_name> > backup_$(date +%F).sql

# 2. Dump a local database using a specific user
mariadb-dump -h 127.0.0.1 -P 3306 -u <user> -p'<password>' --single-transaction --routines --triggers <db_name> > backup_$(date +%F).sql

# 3. Dump and compress directly into .sql.gz (saves disk space)
sudo mariadb-dump --single-transaction --routines --triggers <db_name> | gzip > backup_$(date +%F).sql.gz

# 4. Dump from remote Hostinger safely (consistent snapshot without locking live tables)
mariadb-dump -h srv1276.hstgr.io -P 3306 -u <user> -p'<password>' --single-transaction --routines --triggers <remote_db> > remote_$(date +%F).sql

# 5. Dump ONLY table structure (no rows / data)
sudo mariadb-dump --no-data <db_name> > schema_only.sql

# 6. Dump ONLY data (INSERT statements, no CREATE TABLE)
sudo mariadb-dump --no-create-info <db_name> > data_only.sql

# 7. Dump only specific tables from a database
sudo mariadb-dump --single-transaction <db_name> users orders payments > tables_backup.sql

# 8. Dump a database while skipping huge log/cache tables
sudo mariadb-dump --single-transaction --ignore-table=<db_name>.sessions --ignore-table=<db_name>.audit_logs <db_name> > slim_backup.sql

# 9. Dump ALL databases on the server into one file
sudo mariadb-dump --all-databases --single-transaction --routines --triggers --events > full_server_$(date +%F).sql
```

> **Flag Guide:**
> - `--single-transaction` — clean InnoDB snapshot without locking tables.
> - `--routines` — includes stored procedures & functions.
> - `--triggers` — includes table triggers.
> - `--add-drop-table` — included by default in standard dumps (`DROP TABLE IF EXISTS` before `CREATE TABLE`).

---

## 5. How to Fill a New or Existing Database with a SQL Dump

### Case A: Fill a Brand-New Database from a `.sql` File

```bash
# 1. Create the empty database first
sudo mariadb -e "CREATE DATABASE IF NOT EXISTS new_db CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;"

# 2. Import the .sql dump into it
sudo mariadb new_db < /path/to/dump.sql
```

If importing a compressed `.sql.gz` dump:

```bash
zcat /path/to/dump.sql.gz | sudo mariadb new_db
```

*(If you already have user credentials with privileges on `new_db`, you can skip `sudo` and run:)*
```bash
mariadb -h 127.0.0.1 -u <user> -p'<password>' new_db < /path/to/dump.sql
```

### Case B: Replace / Refill an Existing Database Cleanly

If the database already has old tables that might conflict or linger, back it up first, recreate it empty, and re-import:

```bash
# 1. Safety backup of current state
sudo mariadb-dump --single-transaction existing_db > existing_db_before_reset.sql

# 2. Drop and recreate empty database
sudo mariadb -e "DROP DATABASE IF EXISTS existing_db; CREATE DATABASE existing_db CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;"

# 3. Fill it with the new SQL dump
sudo mariadb existing_db < /path/to/new_dump.sql
```

### Case C: Import Inside the Interactive `mariadb` Shell (`SOURCE`)

If you are already inside `mariadb` or `sudo mariadb`:

```sql
CREATE DATABASE IF NOT EXISTS new_db CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE new_db;
SOURCE /home/shadow/Projects/fashion_2.0/db_fashion.sql;
```

### Case D: Helpful Import Fixes (Large Files / Foreign Keys / Collation)

```bash
# Large dump failing with "MySQL server has gone away" or packet size error:
sudo mariadb --max-allowed-packet=512M new_db < huge_dump.sql

# Force continue if a few non-critical statements fail:
sudo mariadb --force new_db < dump.sql

# Replace MySQL 8 collation if needed for older servers:
sed 's/utf8mb4_0900_ai_ci/utf8mb4_unicode_ci/g' dump.sql | sudo mariadb new_db

# Strip MariaDB sandbox header line if importing into plain MySQL:
tail -n +2 dump.sql | mysql -u root -p new_db
```

---

## 6. How to See Different Tables & Columns in a Database

### List Tables Inside the `mariadb` Shell

```sql
-- Switch to the database first
USE examcampus;

-- List all tables and views
SHOW TABLES;

-- List tables with type (BASE TABLE vs VIEW)
SHOW FULL TABLES;

-- Filter table names using a pattern
SHOW TABLES LIKE '%user%';

-- Detailed table summary (Engine, Row estimate, Data size, Collation)
SHOW TABLE STATUS;
SHOW TABLE STATUS\G
```

### Exact Table Sizes & Row Estimates (Sorted Largest First)

```sql
SELECT
  table_name,
  engine,
  table_rows AS approx_rows,
  ROUND((data_length + index_length) / 1024, 2) AS size_kb
FROM information_schema.tables
WHERE table_schema = 'examcampus'
ORDER BY (data_length + index_length) DESC;
```

### Inspect Table Columns, Types, Indexes & Relationships

```sql
-- Show column names, types, NULLability, keys (PRI/UNI/MUL), defaults
DESCRIBE users;
-- (or: SHOW COLUMNS FROM users;)
-- (or with comments & collation: SHOW FULL COLUMNS FROM users;)

-- Show the exact CREATE TABLE SQL (constraints, foreign keys, charset)
SHOW CREATE TABLE users\G

-- Show indexes on a table
SHOW INDEX FROM users;

-- List all foreign keys in the database
SELECT
  table_name,
  column_name,
  constraint_name,
  referenced_table_name,
  referenced_column_name
FROM information_schema.KEY_COLUMN_USAGE
WHERE table_schema = 'examcampus'
  AND referenced_table_name IS NOT NULL;

-- Search for a column name across ALL tables in a database
SELECT table_name, column_name, data_type, is_nullable
FROM information_schema.columns
WHERE table_schema = 'examcampus'
  AND column_name LIKE '%email%';
```

### Quick One-Liner from Bash (Without Entering Shell)

```bash
mariadb -h 127.0.0.1 -u examcampus -p'069cf9a9cc45bad5cf36357a' examcampus -e "SHOW TABLES;"
sudo mariadb <db_name> -e "DESCRIBE users;"
```

---

## 7. How to Run SQL Queries Inside a Database

### Method 1: Interactively Inside `mariadb`

```bash
# Enter MariaDB and pick a database directly
sudo mariadb examcampus
# OR with a project user:
mariadb -h 127.0.0.1 -u examcampus -p'<password>' examcampus
```

Once inside (`MariaDB [examcampus]>`):

```sql
-- Switch database anytime
USE proptrue;

-- Read rows (always use LIMIT on unfamiliar tables)
SELECT id, name, email, created_at FROM users ORDER BY id DESC LIMIT 10;

-- Count rows in a table
SELECT COUNT(*) AS total_users FROM users;

-- Filter with WHERE / LIKE / IN / IS NULL
SELECT * FROM orders WHERE status = 'pending' AND created_at >= '2026-10-01' LIMIT 20;
SELECT * FROM users WHERE email LIKE '%@gmail.com';

-- Group & aggregate
SELECT status, COUNT(*) AS count FROM orders GROUP BY status;

-- Join two tables
SELECT o.id, u.email, o.total_amount
FROM orders o
JOIN users u ON u.id = o.user_id
LIMIT 10;

-- Insert a row
INSERT INTO topics (name, slug) VALUES ('Tech', 'tech');

-- Safe Update / Delete pattern (ALWAYS test inside a transaction first!)
START TRANSACTION;
UPDATE users SET role = 'ADMIN' WHERE id = 5;
SELECT id, email, role FROM users WHERE id = 5;
-- Looks good? Run: COMMIT;
-- Made a mistake? Run: ROLLBACK;
COMMIT;
```

### Method 2: Run One-Off Queries from the Linux Terminal

```bash
# Single query directly from bash
sudo mariadb examcampus -e "SELECT id, email, role FROM User LIMIT 10;"

# Run a multi-line query or .sql script file
sudo mariadb examcampus < my_queries.sql

# Export query result as TSV (tab-separated) or CSV
mariadb -B -e "SELECT id, email FROM users;" <db_name> > users.tsv
mariadb -B -e "SELECT id, email FROM users;" <db_name> | sed 's/\t/,/g' > users.csv
```

> **Remember:** Every SQL statement inside `mariadb` must end with `;` or `\G`. If you see `->` on the next line, MariaDB is waiting for your closing `;` (or type `\c` to cancel the statement).

---

## 8. Interactive Commands Inside the `mariadb` Shell (`MariaDB [...]>` )

Once you run `mariadb` (or `sudo mariadb`) in your terminal, these are all the built-in client commands (verified from `mariadb 13.1.2` `\h`):

| Command | Short Form | What It Does | Example / When to Use |
|---|---|---|---|
| `help` / `?` | `\h` / `\?` | Show built-in client command list | `\h` |
| `use <db>` | `\u <db>` | Switch active database | `USE proptrue;` or `\u proptrue` |
| `status` | `\s` | Show server version, current DB, user, socket/host, uptime, charset | `\s` |
| `ego` | `\G` | Send query and display each row **vertically** (column: value) | `SELECT * FROM users LIMIT 2\G` |
| `go` | `\g` | Send query normally (same as `;`) | `SHOW TABLES\g` |
| `clear` | `\c` | Clear/cancel the current half-typed multi-line query | Stuck at `->` or `'>`? Type `'\c` or `\c` |
| `source <file>` | `\. <file>` | Execute a `.sql` script file inside the active session | `SOURCE /path/to/dump.sql` or `\. dump.sql` |
| `system <cmd>` | `\! <cmd>` | Run a Linux shell command without leaving MariaDB | `\! ls -lh` or `\! pwd` |
| `pager [cmd]` | `\P [cmd]` | Pipe wide/long query results through `less`, `grep`, etc. | `pager less -S` (scroll sideways!) |
| `nopager` | `\n` | Turn off pager and print back to stdout | `nopager` |
| `tee <file>` | `\T <file>` | Log all subsequent input & query output to a file | `TEE session_log.txt` |
| `notee` | `\t` | Stop logging to the `tee` file | `NOTEE` |
| `edit` | `\e` | Open current/last query in `$EDITOR` (`nano`/`nvim`/`vim`) | `\e` |
| `print` | `\p` | Print current buffered SQL statement without executing | `\p` |
| `warnings` | `\W` | Automatically print SQL warnings after each statement | `WARNINGS` |
| `nowarning` | `\w` | Stop automatically printing warnings | `NOWARNING` |
| `delimiter <str>` | `\d <str>` | Change statement terminator (needed when writing triggers/procedures) | `DELIMITER //` ... `DELIMITER ;` |
| `connect [db] [host]` | `\r` | Reconnect to server (or switch DB/host) | `\r examcampus` |
| `charset <name>` | `\C <name>` | Switch client character set | `CHARSET utf8mb4` |
| `prompt <fmt>` | `\R <fmt>` | Customize the prompt (`\u`=user, `\h`=host, `\d`=db) | `PROMPT \u@\h [\d]> ` |
| `costs` | `\Q` | Toggle showing query optimizer cost after each query | `costs` |
| `rehash` | `\#` | Rebuild Tab-completion cache for table/column names | `\#` |
| `sandbox` | `\-` | Enable sandbox mode (blocks `\!` and `SOURCE` file reads) | `\-` |
| `quit` / `exit` | `\q` | Exit the MariaDB prompt (also `Ctrl+D`) | `EXIT;` or `\q` |

### Handy Interactive Workflow Tips

- **Wide tables unreadable?** Run `pager less -S` once (press `q` to close each result, arrow keys to scroll left/right), or end queries with `\G` instead of `;`.
- **Save output of interactive debugging:** Run `TEE debug.log`, execute your `SELECT`s, then `NOTEE`.
- **Quickly check a `.sql` file path without exiting:** Run `\! ls -la *.sql`, then `SOURCE filename.sql`.

---

## 9. Service Management (`systemd`) & Logs

```bash
# Check if MariaDB is running
systemctl status mariadb

# Start / Stop / Restart MariaDB
sudo systemctl start mariadb
sudo systemctl stop mariadb
sudo systemctl restart mariadb

# Enable or disable auto-start on boot
sudo systemctl enable mariadb
sudo systemctl disable mariadb

# View server error/startup logs
journalctl -u mariadb -n 50 --no-pager

# Check listening TCP port (3306) and socket
ss -tlnp | grep 3306
ls -la /run/mysqld/mysqld.sock

# Config files location
ls -la /etc/my.cnf /etc/my.cnf.d/
```

---

## 10. Debugging, Locks & Maintenance

```sql
-- See all active connections & running queries
SHOW FULL PROCESSLIST;

-- Kill a stuck query or connection by Id (from SHOW FULL PROCESSLIST)
KILL 123;

-- Inspect running InnoDB transactions & lock waits
SELECT * FROM information_schema.INNODB_TRX\G
SHOW ENGINE INNODB STATUS\G

-- Check timeouts, connection limits, charsets, and socket/datadir
SHOW VARIABLES LIKE 'wait_timeout';
SHOW VARIABLES LIKE 'max_connections';
SHOW VARIABLES LIKE 'character_set%';
SHOW VARIABLES LIKE 'datadir';
```

```bash
# Check all databases/tables for corruption
sudo mariadb-check --all-databases --check

# Auto-repair and optimize tables if needed
sudo mariadb-check --all-databases --auto-repair --optimize
```

---

## 11. Laravel & Prisma Quick Commands

### Laravel (`artisan`)

```bash
php artisan db:show                 # Show active DB connection & table summary
php artisan migrate:status          # Check applied vs pending migrations
php artisan migrate                 # Run pending migrations
php artisan migrate:fresh --seed    # Wipe DB & rerun all migrations + seeders (DEV ONLY!)
php artisan tinker                  # Interactive PHP shell to query models
```

### Prisma (`Node / TypeScript`)

```bash
npx prisma validate                 # Validate schema.prisma
npx prisma generate                 # Regenerate Prisma Client
npx prisma migrate dev              # Create & apply migration locally (needs SHADOW_DATABASE_URL)
npx prisma migrate deploy           # Apply existing migrations (safe for staging/prod)
npx prisma db push                  # Push schema changes without migration files
npx prisma db pull                  # Pull existing DB tables into schema.prisma
npx prisma studio                   # Open browser DB viewer (http://localhost:5555)
```

---

## 12. Common Errors & Fixes on This Machine

| Error | Cause | Fix |
|---|---|---|
| `ERROR 1698 (28000): Access denied for user 'shadow'@'localhost'` | Connecting over TCP (`127.0.0.1`) with `unix_socket` user `shadow` | Run `mariadb` (Unix socket), or set `DB_HOST=localhost` + `DB_SOCKET=/run/mysqld/mysqld.sock`, or create a password user for `'user'@'127.0.0.1'`. |
| `ERROR 1045 (28000): Access denied for user 'X'@'localhost' (using password: YES)` | Wrong password in `.env`, or missing `'X'@'127.0.0.1'` / `'X'@'localhost'` account | Reset password with `sudo mariadb` -> `ALTER USER ... IDENTIFIED BY '...'; FLUSH PRIVILEGES;`. |
| `ERROR 2002 (HY000): Can't connect to server` | `mariadb.service` is stopped | Start it: `sudo systemctl start mariadb`. |
| `ERROR 1044 (42000): Access denied for user ... to database 'X'` | User has not been granted privileges on that DB | Run `GRANT ALL PRIVILEGES ON X.* TO 'user'@'127.0.0.1'; FLUSH PRIVILEGES;` via `sudo mariadb`. |
| `Prisma P3014: Could not create the shadow database` | User lacks `CREATE` privilege or `SHADOW_DATABASE_URL` is missing | Create `<db>_shadow`, grant `ALL PRIVILEGES` on it, and set `SHADOW_DATABASE_URL` in `.env`. |
| `ER_ACCESS_DENIED_ERROR` on `root@127.0.0.1` from Node/PHP | `'root'@'localhost'` uses `unix_socket` and rejects non-root TCP logins | Never use `root` in local `.env`; create a dedicated `'app_user'@'127.0.0.1'` with a password. |
