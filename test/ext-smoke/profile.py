#!/usr/bin/env python3
"""Helper for the profile database of a test profile.
  profile.py ready   <data-home>               exit 0 when the profile and extension tables exist
  profile.py seed    <data-home> <zip> <name>  install an extension zip (no file dialog)
  profile.py nofilters <data-home>             switch Orion's own filter lists off (no network)"""
import os, shutil, sqlite3, sys, uuid

cmd, home = sys.argv[1], sys.argv[2]
base = os.path.join(home, "oriongtk")
db = os.path.join(base, "profiles.db")
try:
    c = sqlite3.connect(db, timeout=5)
    if cmd == "ready":
        n = c.execute("select count(*) from profiles").fetchone()[0]
        c.execute("select count(*) from extensions").fetchone()
        c.execute("select count(*) from filter_lists").fetchone()
        sys.exit(0 if n >= 1 else 1)
    if cmd == "nofilters":
        c.execute("update filter_lists set is_enabled=0")
        c.commit()
    elif cmd == "seed":
        zip_path, name = sys.argv[3], sys.argv[4]
        fetch = os.path.join(base, "webextensions_fetch")
        os.makedirs(fetch, exist_ok=True)
        sku = str(uuid.uuid4())
        shutil.copy(zip_path, os.path.join(fetch, sku))
        profile = c.execute("select id from profiles limit 1").fetchone()[0]
        seq = (c.execute("select max(seq_num) from extensions").fetchone()[0] or 0) + 1
        c.execute(
            "insert into extensions (id, profile_id, sku, type, file_path, name, description, icon_ref,"
            " is_enabled, last_updated_at, activate_shortcut, lock_shortcut, version, do_not_update,"
            " has_options, seq_num) values (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            (str(uuid.uuid4()), profile, sku, 1, os.path.join(fetch, sku), name, "", "", 1, 0, "", "", "", 0, 0, seq))
        c.commit()
except sqlite3.Error:
    sys.exit(1)
