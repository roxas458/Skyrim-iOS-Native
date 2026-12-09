"""Unit tests for tools/script_ext_patches.py."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))

import script_ext_patches  # noqa: E402

GOG_SHA = '89e7020487e80f20ddc92ea641c4433b2c6839a82f45a076e414d167d11dd0fe'
STEAM_SHA = '19406942e48724d797300c4ea6be9ac69a32f670b8c35db09279a2258422739f'

for sha in (GOG_SHA, STEAM_SHA):
    assert script_ext_patches.is_supported(sha)
    assert script_ext_patches.is_supported(sha.upper())
assert not script_ext_patches.is_supported('0' * 64)

# The 40 table relocations are shared by both FNV 1.4.0.525 builds; the 3 legacy hooks are extra.
assert len(script_ext_patches._FNV_140525_CMDTABLE_RELOCS) == 40
assert len(script_ext_patches._FNV_LEGACY_SCRIPT_EXT_HOOKS) == 3
assert not set(script_ext_patches._FNV_140525_CMDTABLE_RELOCS) & set(script_ext_patches._FNV_LEGACY_SCRIPT_EXT_HOOKS)

for sha in (GOG_SHA, STEAM_SHA):
    legacy = script_ext_patches.expected_labels(sha)
    assert len(legacy) == 43, f'{sha}: legacy profile has {len(legacy)} labels'
    fme = script_ext_patches.expected_labels(sha, mode='fme')
    assert len(fme) == 40, f'{sha}: fme profile has {len(fme)} labels'
    assert legacy - fme == set(script_ext_patches._FNV_LEGACY_SCRIPT_EXT_HOOKS)
    # default mode must stay 'legacy' for backward compatibility
    assert script_ext_patches.expected_labels(sha) == script_ext_patches.expected_labels(sha, mode='legacy')
assert script_ext_patches.expected_labels('f' * 64) == set()
assert script_ext_patches.expected_labels('f' * 64, mode='fme') == set()
assert script_ext_patches.expected_labels('') == set()

# Unknown mode fails closed instead of silently patching nothing.
try:
    script_ext_patches.expected_labels(STEAM_SHA, mode='bogus')
except ValueError:
    pass
else:
    raise AssertionError('Expected ValueError for unknown ScriptCommands patch mode')


def synthetic_tu(profile):
    """Synthetic TU with every label of `profile` at its exact occurrence count plus a bystander."""
    chunks = [
        '#include "rt.h"\n',
        'void g_dummy(CPU *c) {\n',
        'L_999999: /* CMP EAX,0x1280 */\n',
        '  t0=((V)0x1280ULL);\n',
    ]
    for label, (old, _, count) in sorted(profile.items()):
        chunks.append(f'{label} /* test */\n')
        for idx in range(count):
            chunks.append(f'  t{idx}={old.decode()};\n')
    chunks.append('}\n')
    return ''.join(chunks).encode()


# --- mode='legacy' (default): 43 labels, including the three hand-written host hooks -----------
for sha in (GOG_SHA, STEAM_SHA):
    expected = script_ext_patches.expected_labels(sha)
    synthetic = synthetic_tu(script_ext_patches.SCRIPT_EXT_PROFILES[sha])

    patched, matched = script_ext_patches.patch_tu(synthetic, sha)
    assert matched == expected, f'{sha}: mismatch {expected ^ matched}'
    assert b'extern uint32_t host_script_cmd_base, host_script_cmd_max_opcode, host_script_cmd_count;' in patched
    assert b'extern void host_script_apply_goto(uint32_t runner_ebp);' in patched
    assert b'extern void host_script_apply_goto_main(uint32_t runner_ebp);' in patched
    assert b'extern void host_script_on_game_loaded(void);' in patched
    assert b'{host_script_apply_goto_main(ebp);RT_BRANCH(0x5e1035u);goto L_5e0f5c;}' in patched
    assert b'{host_script_apply_goto(ebp);RT_BRANCH(0x5e134cu);goto L_5e127b;}' in patched
    assert b'X87CHK(0x848c72u,2);{X87_PRE;SAVE_REGS;g_848ca0(c);LOAD_REGS;X87_POST;}host_script_on_game_loaded();' in patched
    assert b'L_999999: /* test */\n' not in patched
    # Bystander label must keep its original 0x1280 literal.
    bystander_block = patched.split(b'L_999999:', 1)[1].split(b'\nL_', 1)[0]
    assert b'((V)0x1280ULL)' in bystander_block
    assert b'host_script_cmd_max_opcode' not in bystander_block

    # Explicit mode='legacy' is identical to the default.
    assert script_ext_patches.patch_tu(synthetic, sha, mode='legacy') == (patched, matched)

# --- mode='fme': 40 table relocations only, no legacy hook externs ------------------------------
for sha in (GOG_SHA, STEAM_SHA):
    expected = script_ext_patches.expected_labels(sha, mode='fme')
    synthetic = synthetic_tu(script_ext_patches.SCRIPT_EXT_PROFILES[sha])

    patched, matched = script_ext_patches.patch_tu(synthetic, sha, mode='fme')
    assert matched == expected, f'{sha}: fme mismatch {expected ^ matched}'
    assert len(matched) == 40
    assert b'extern uint32_t host_script_cmd_base, host_script_cmd_max_opcode, host_script_cmd_count;' in patched
    # minimal extern block: none of the three legacy host hook declarations
    assert b'extern void host_script_apply_goto(uint32_t runner_ebp);' not in patched
    assert b'extern void host_script_apply_goto_main(uint32_t runner_ebp);' not in patched
    assert b'extern void host_script_on_game_loaded(void);' not in patched
    # legacy hook blocks are left byte-identical (they are untouched in fme mode)
    assert b'{RT_BRANCH(0x5e1035u);goto L_5e0f5c;}' in patched
    assert b'{RT_BRANCH(0x5e134cu);goto L_5e127b;}' in patched
    assert b'host_script_apply_goto' not in patched
    assert b'host_script_on_game_loaded' not in patched
    # table relocations still applied
    assert b'((V)host_script_cmd_max_opcode)' in patched
    assert b'((V)(host_script_cmd_base+0x20u))' in patched
    bystander_block = patched.split(b'L_999999:', 1)[1].split(b'\nL_', 1)[0]
    assert b'((V)0x1280ULL)' in bystander_block

# Unknown SHA leaves input untouched, in both modes.
for mode in ('legacy', 'fme'):
    synthetic = synthetic_tu(script_ext_patches.SCRIPT_EXT_PROFILES[STEAM_SHA])
    untouched, none_matched = script_ext_patches.patch_tu(synthetic, 'f' * 64, mode=mode)
    assert untouched == synthetic and none_matched == set()

# Fail-closed check: wrong occurrence count inside a matched label raises ValueError.
for sha in (GOG_SHA, STEAM_SHA):
    bad = b'#include "rt.h"\nvoid g_bad(CPU *c){\nL_593909:\n  t0=((V)0x1280ULL);\n}\n'
    try:
        script_ext_patches.patch_tu(bad, sha)
    except ValueError:
        pass
    else:
        raise AssertionError('Expected ValueError for mismatched occurrence count')
    try:
        script_ext_patches.patch_tu(bad, sha, mode='fme')
    except ValueError:
        pass
    else:
        raise AssertionError('Expected ValueError for mismatched occurrence count (fme)')

print('PASS: all 43 legacy / 40 fme ScriptCommands relocation specs verified for GOG + Steam '
      'with strict scoping and fail-closed checks')