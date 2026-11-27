#include <stdio.h>
#include <sqlite3.h>

#define APP_DB_PATH "/system_data/priv/mms/app.db"

/*
 * Every tbl_iconinfo_* table gets two triggers that rewrite appDrmType 1 to 5
 * on insert and update, plus a one-shot backfill for rows that already exist.
 * Table names come from sqlite_master, so they are quoted with %w instead of
 * being pasted in raw.
 */
static const char ICONINFO_TABLES_SQL[] =
    "select name from sqlite_master where type='table' "
    "and name glob 'tbl_iconinfo_*';";

static const char DRM_TRIGGERS_SQL[] =
    "create trigger if not exists \"trig_update_drm_%w\" "
    "after update of appDrmType on \"%w\" when new.appDrmType=1 "
    "begin update \"%w\" set appDrmType=5 where titleId=new.titleId; end;"
    "create trigger if not exists \"trig_insert_drm_%w\" "
    "after insert on \"%w\" when new.appDrmType=1 "
    "begin update \"%w\" set appDrmType=5 where titleId=new.titleId; end;"
    "update \"%w\" set appDrmType=5 where appDrmType=1;";

static int install_drm_triggers(sqlite3* db, char** tables, int n_tables)
{
    int rc = sqlite3_exec(db, "begin immediate;", 0, 0, 0);
    if(rc != SQLITE_OK)
        return rc;

    /* sqlite3_get_table puts the column header at [0], rows follow. */
    for(int i = 1; i <= n_tables && rc == SQLITE_OK; i++)
    {
        const char* t = tables[i];
        char* sql = sqlite3_mprintf(DRM_TRIGGERS_SQL, t, t, t, t, t, t, t);
        rc = sql ? sqlite3_exec(db, sql, 0, 0, 0) : SQLITE_NOMEM;
        sqlite3_free(sql);
    }

    if(rc == SQLITE_OK)
        rc = sqlite3_exec(db, "commit;", 0, 0, 0);
    if(rc != SQLITE_OK)
        sqlite3_exec(db, "rollback;", 0, 0, 0);
    return rc;
}

int patch_app_db(void)
{
    sqlite3* db = 0;
    char** tables = 0;
    int n_tables = 0;
    int n_cols = 0;
    int rc = sqlite3_open_v2(APP_DB_PATH, &db, SQLITE_OPEN_READWRITE, 0);

    if(rc == SQLITE_OK)
        rc = sqlite3_get_table(db, ICONINFO_TABLES_SQL, &tables, &n_tables, &n_cols, 0);
    if(rc == SQLITE_OK && n_tables > 0)
        rc = install_drm_triggers(db, tables, n_tables);
    sqlite3_free_table(tables);

    if(rc != SQLITE_OK)
        fprintf(stderr, "app.db patch failed (SQLite %d): %s\n", rc,
                db ? sqlite3_errmsg(db) : "cannot allocate database handle");

    int close_rc = sqlite3_close(db);
    return (rc != SQLITE_OK || close_rc != SQLITE_OK) ? -1 : 0;
}
