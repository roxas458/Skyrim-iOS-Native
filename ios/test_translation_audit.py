#!/usr/bin/env python3
import json
import pathlib
import tempfile
from translation_audit import audit
with tempfile.TemporaryDirectory() as work:
    p=pathlib.Path(work)
    table=p/"table.c"
    table.write_text("const uint32_t rt_fn_addr[] = {0x401000u};\nconst GuestFn rt_fn_ptr[] = {g_401000};\nconst int rt_fn_count = 1;\n")
    (p/"stubs.c").write_text('#include "rt.h"\n')
    (p/"tu_000.c").write_text("/* synthetic inventory fixture */\n")
    report=p/"emit_report.json"
    report.write_text(json.dumps({"emitted":1,"skipped":0}))
    assert audit(p,0x401000)["static_inventory_passed"]
    assert audit(p,0x402000)["static_blockers"]==["entry_not_emitted"]
    report.write_text(json.dumps({"emitted":1,"skipped":1}))
    (p/"stubs.c").write_text("void g_402000(CPU *c){rt_fallback(c,0x402000u);}\n")
    assert set(audit(p,0x401000)["static_blockers"])=={"skipped_functions","interpreter_fallback_required"}
    table.write_text(table.read_text().replace("g_401000","g_402000"))
    try: audit(p,0x401000)
    except ValueError: pass
    else: raise AssertionError("Mismatched dispatch symbols accepted")
print("PASS: missing entry, skipped function, fallback and malformed dispatch rejection")
