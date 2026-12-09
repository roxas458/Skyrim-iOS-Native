"""Build-time relocation patcher for extending the game's ScriptCommands table.

Two profiles can be applied to a translated TU:

  mode='legacy'  the 40 ScriptCommands table relocations plus the three hand-written hooks
                 that needed host callbacks (kept for the pre-FME translation path)
  mode='fme'     only the 40 table relocations; the hooks themselves come from
                 upstream/fme/hooks.txt via emit.py --hooks, so no host externs are needed
"""

_EX_BASE = b'((V)host_script_cmd_base)'
_EX_MAX = b'((V)host_script_cmd_max_opcode)'
_EX_CNT = b'((V)host_script_cmd_count)'


def _off(delta: int) -> bytes:
    return f'((V)(host_script_cmd_base+0x{delta:x}u))'.encode()


# Fallout: New Vegas 1.4.0.525 — every place that reads the vanilla ScriptCommands table
# (count 0x280, max opcode 0x1280, base 0x1190910). Keyed by label -> (old_literal, replacement,
# expected occurrence count) inside that label's instruction block.
_FNV_140525_CMDTABLE_RELOCS = {
    'L_593909:': (b'((V)0x1280ULL)', _EX_MAX, 3),
    'L_5b115b:': (b'((V)0x1280ULL)', _EX_MAX, 3),
    'L_5b1170:': (b'((V)0x1190910ULL)', _EX_BASE, 3),
    'L_5b19a0:': (b'((V)0x280ULL)', _EX_CNT, 3),
    'L_5b19af:': (b'((V)0x1190910ULL)', _EX_BASE, 1),
    'L_5b19cc:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5b19f6:': (b'((V)0x1190918ULL)', _off(0x08), 1),
    'L_5bcbdd:': (b'((V)0x280ULL)', _EX_CNT, 3),
    'L_5bcc08:': (b'((V)0x119091cULL)', _off(0x0c), 1),
    'L_5bcc2b:': (b'((V)0x1190910ULL)', _EX_BASE, 1),
    'L_5bcc4e:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5bcc6e:': (b'((V)0x119091cULL)', _off(0x0c), 1),
    'L_5bcc84:': (b'((V)0x119091cULL)', _off(0x0c), 1),
    'L_5bcca4:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5bccb6:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5bccd2:': (b'((V)0x119091cULL)', _off(0x0c), 1),
    'L_5bcce2:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5bccf2:': (b'((V)0x1190910ULL)', _EX_BASE, 1),
    'L_5bcd11:': (b'((V)0x119091cULL)', _off(0x0c), 1),
    'L_5bcd21:': (b'((V)0x1190910ULL)', _EX_BASE, 1),
    'L_5bcd40:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5bcd52:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5bcd6e:': (b'((V)0x1190914ULL)', _off(0x04), 1),
    'L_5bcd7e:': (b'((V)0x1190910ULL)', _EX_BASE, 1),
    'L_5bcd9d:': (b'((V)0x1190910ULL)', _EX_BASE, 1),
    'L_681238:': (b'((V)0x1280ULL)', _EX_MAX, 3),
    'L_681255:': (b'((V)0x280ULL)', _EX_CNT, 3),
    'L_681274:': (b'((V)0x280ULL)', _EX_CNT, 3),
    'L_681709:': (b'((V)0x1190930ULL)', _off(0x20), 1),
    'L_68171f:': (b'((V)0x1190920ULL)', _off(0x10), 1),
    'L_681750:': (b'((V)0x1190930ULL)', _off(0x20), 1),
    'L_681ae9:': (b'((V)0x1190930ULL)', _off(0x20), 1),
    'L_681cdc:': (b'((V)0x1190910ULL)', _EX_BASE, 1),
    'L_6820fd:': (b'((V)0x1190924ULL)', _off(0x14), 1),
    'L_68228a:': (b'((V)0x1190922ULL)', _off(0x12), 1),
    'L_6822fd:': (b'((V)0x1190924ULL)', _off(0x14), 1),
    'L_682350:': (b'((V)0x1190924ULL)', _off(0x14), 1),
    'L_6823b0:': (b'((V)0x1190924ULL)', _off(0x14), 1),
    'L_87a906:': (b'((V)0x1190922ULL)', _off(0x12), 1),
    'L_87a946:': (b'((V)0x1190924ULL)', _off(0x14), 1),
}

# Legacy (pre-FME) hooks: game-code entry points that need host callbacks, so they could not be
# expressed in the declarative hooks.txt dialect. Only applied in mode='legacy'.
_FNV_LEGACY_SCRIPT_EXT_HOOKS = {
    'L_5e1035:': (
        b'{RT_BRANCH(0x5e1035u);goto L_5e0f5c;}',
        b'{host_script_apply_goto_main(ebp);RT_BRANCH(0x5e1035u);goto L_5e0f5c;}',
        1,
    ),
    'L_5e134c:': (
        b'{RT_BRANCH(0x5e134cu);goto L_5e127b;}',
        b'{host_script_apply_goto(ebp);RT_BRANCH(0x5e134cu);goto L_5e127b;}',
        1,
    ),
    'L_848c72:': (
        b'X87CHK(0x848c72u,2);{X87_PRE;SAVE_REGS;g_848ca0(c);LOAD_REGS;X87_POST;}',
        b'X87CHK(0x848c72u,2);{X87_PRE;SAVE_REGS;g_848ca0(c);LOAD_REGS;X87_POST;}host_script_on_game_loaded();',
        1,
    ),
}

# Keyed by lowercase executable SHA-256 -> {label: (old_literal, replacement, expected_count)}.
# FNV 1.4.0.525 has the same code layout in the GOG and Steam (after Steamless) builds, so both
# share the relocation table; the fail-closed occurrence counts catch any profile/layout drift.
FNV_GOG_SHA256 = '89e7020487e80f20ddc92ea641c4433b2c6839a82f45a076e414d167d11dd0fe'
FNV_STEAM_UNPACKED_SHA256 = '19406942e48724d797300c4ea6be9ac69a32f670b8c35db09279a2258422739f'

_LEGACY_PROFILE = dict(_FNV_140525_CMDTABLE_RELOCS, **_FNV_LEGACY_SCRIPT_EXT_HOOKS)
_PROFILES_BY_MODE = {
    'legacy': _LEGACY_PROFILE,
    'fme': _FNV_140525_CMDTABLE_RELOCS,
}

SCRIPT_EXT_PROFILES = {
    FNV_GOG_SHA256: _LEGACY_PROFILE,
    FNV_STEAM_UNPACKED_SHA256: _LEGACY_PROFILE,
}

_EXTERN_DECL = (
    b'#include "rt.h"\n'
    b'extern uint32_t host_script_cmd_base, host_script_cmd_max_opcode, host_script_cmd_count;\n'
    b'extern void host_script_apply_goto(uint32_t runner_ebp);\n'
    b'extern void host_script_apply_goto_main(uint32_t runner_ebp);\n'
    b'extern void host_script_on_game_loaded(void);\n'
)

# mode='fme': hooks.txt bodies call the host shim directly, so only the table globals are needed.
_EXTERN_DECL_FME = (
    b'#include "rt.h"\n'
    b'extern uint32_t host_script_cmd_base, host_script_cmd_max_opcode, host_script_cmd_count;\n'
)

_EXTERN_DECLS = {'legacy': _EXTERN_DECL, 'fme': _EXTERN_DECL_FME}


def _profile(exe_sha256: str, mode: str = 'legacy'):
    if mode not in _PROFILES_BY_MODE:
        raise ValueError(f'Unknown ScriptCommands patch mode {mode!r}; expected one of {sorted(_PROFILES_BY_MODE)}')
    if not exe_sha256 or exe_sha256.lower() not in SCRIPT_EXT_PROFILES:
        return None
    return _PROFILES_BY_MODE[mode]


def is_supported(exe_sha256: str, mode: str = 'legacy') -> bool:
    return _profile(exe_sha256, mode) is not None


def expected_labels(exe_sha256: str, mode: str = 'legacy') -> set[str]:
    profile = _profile(exe_sha256, mode)
    return set(profile or ())


def patch_tu(content: bytes, exe_sha256: str, mode: str = 'legacy') -> tuple[bytes, set[str]]:
    """Redirect ScriptCommands table references in matching instruction blocks."""
    profile = _profile(exe_sha256, mode)
    if not profile:
        return content, set()

    # Quick pre-filter so untouched TUs avoid line splitting.
    if not any(old in content for old, _, _ in profile.values()):
        return content, set()

    lines = content.splitlines(keepends=True)
    matched: set[str] = set()
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith(b'L_'):
            label = line.split(b':', 1)[0].decode('ascii', 'ignore') + ':'
            spec = profile.get(label)
            if spec is not None:
                old, new, expected_count = spec
                j = i + 1
                while j < len(lines) and not lines[j].startswith(b'L_') and not lines[j].startswith(b'}'):
                    j += 1
                block = b''.join(lines[i + 1:j])
                actual_count = block.count(old)
                if actual_count != expected_count:
                    raise ValueError(
                        f'ScriptCommands patch mismatch at {label}: expected {expected_count} of {old!r}, got {actual_count}'
                    )
                if label in matched:
                    raise ValueError(f'Duplicate ScriptCommands patch label {label}')
                patched_block = block.replace(old, new)
                lines[i + 1:j] = patched_block.splitlines(keepends=True)
                matched.add(label)
                i += 1 + len(patched_block.splitlines())
                continue
        i += 1

    if not matched:
        return content, matched

    out = b''.join(lines)
    if b'#include "rt.h"\n' not in out:
        raise ValueError('Missing #include "rt.h" in patched translation unit')
    out = out.replace(b'#include "rt.h"\n', _EXTERN_DECLS[mode], 1)
    return out, matched