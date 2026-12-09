#!/usr/bin/env python3
"""Write the terminal code witnesses of src/terminal.lua from a game.dll image of build 26926980.

dbf_modular/src/terminal_guards.lua: the arrow-code path (definition lookup, instance and stage layout, the
arrow stage update and its input, sync and finish).
dbf_modular/src/terminal_stage_guards.lua: the puzzle-stage path, in groups checked only when they are needed:
  required  how the minigame update picks and resolves the current stage, which stage types finish by themselves
            or wait on something outside the terminal, the shared tail that reports a finished stage (state 2)
  pooled    a definition stage of type 1 draws a stage record from a pool and caches it per instance
  variant   type 28: the second arrow-code update (length at stage+0x108, error timer +0x24, input gate +0x28)
  send      the generated send stub for the stage report (it may stay packed until something sends)
Spans start and end on instruction boundaries. The image is not in git; every page a span touches must be captured.
Evidence for each span: builds/26926980/maps/dbf-modular/hand/terminal.json and README.md there.
"""
import os
import pathlib
import struct

ROOT = pathlib.Path(__file__).resolve().parents[1]
IMAGE = pathlib.Path(os.environ.get(
    'HD2_GAME_IMAGE',
    '/home/goose/Projects/Linux HD2 Mods/builds/26926980/runtime/images/game-26926980.dll'))
GUARDS_OUT = ROOT / 'dbf_modular/src/terminal_guards.lua'
STAGE_OUT = ROOT / 'dbf_modular/src/terminal_stage_guards.lua'
IMAGE_STAMP = 0x6b071448  # identifies the input image only; nothing at run time reads a stamp

GUARDS = [
    ('minigame_definition', 0x529dc0, 0xd1,
     'entity -> stage definitions: override map at manager+0x80, else the resource table; 0x36F0 per definition'),
    ('minigame_resource_definition', 0x5299a0, 0x92,
     'resource table at registry+0xF79160: 154 buckets of 16 bytes, definitions at +0x9A0'),
    ('minigame_instance_count', 0x9e2687, 0x19, 'per-frame update loops instances below manager+0x30'),
    ('minigame_instance_layout', 0x9e26c0, 0x29,
     'entity pointer at manager+0x58, 0x1630-byte instance at manager+0x68, records at manager+0x70'),
    ('minigame_stage_layout', 0x9e2706, 0x4b,
     '16 stages: state 0x118 bytes from instance+0x490; the stage record (0x350) comes from the resolver'),
    ('minigame_stage_dispatch', 0x9e302c, 0x35,
     'stage update dispatched on the resolved stage type through the table at 9E3B9C (types 2..32)'),
    ('minigame_arrow_case', 0x9e3061, 0x21, 'type 13 updates through 9E77A0 with stage+0xD8 (the code length)'),
    ('minigame_arrow_table', 0x9e3bc8, 0x4, 'jump-table entry for type 13'),
    ('minigame_arrow_update', 0x9e77a0, 0xad,
     'arrow stage update entry: (manager, state, &length, entity, dt, local interactor)'),
    ('minigame_arrow_lockout', 0x9e784d, 0x2a, 'error timer at state+0x30 resets progress'),
    ('minigame_arrow_progress', 0x9e7887, 0x2d,
     'progress at state+0, input gate at state+0x34, length read only through the third argument'),
    ('minigame_arrow_input', 0x9e78b4, 0xb6,
     'arrows read from controls+0x3FCC+action*32: up 3, right 2, down 4, left 1'),
    ('minigame_arrow_sync', 0x9e796a, 0x43, 'host branch: entity flag bit 0 copies progress to the synced record'),
    ('minigame_arrow_report', 0x9e79b4, 0x10, 'client branch: a progress change reports to the host (C70F40)'),
    ('minigame_arrow_finish', 0x9e7a2f, 0x113,
     'a raised progress plays the arrow sound; at the length a 1 s finish timer, then state 2 (+0x110)'),
    ('minigame_interactor', 0x9fb52d, 0x1c, 'interacting avatar key at instance+0x161C, in-use byte at +0x1620'),
    ('input_action_index', 0x5b9040, 0x28, 'action lookup returns the action number (high dword)'),
]
REQUIRED = [
    ('minigame_stage_select', 0x9e2e4d, 0x51,
     'stage state = instance+0x490+index*0x118 for the synced index at record+4; record from resolver 9E20E0'),
    ('minigame_stage_resolve', 0x9e20fd, 0x39,
     'resolver: definition stage = definition+index*0x350; type 1 asks 9E1980 for a pooled record'),
    ('minigame_stage_overlay', 0x9e1e50, 0x1df,
     'pooled copy overlay: never writes the type (+0), the code length (+0xD8) or the variant length (+0x108)'),
    ('minigame_stage_types', 0x9e3b9c, 0x7c, 'stage update jump table, types 2..32'),
    ('minigame_stage_countdown', 0x9e316a, 0x29, 'type 11 counts down and sets its own state'),
    ('minigame_stage_tail', 0x9e38eb, 0xca,
     'state 2: the local interactor reports the synced stage index to the host (86A0897B)'),
    ('minigame_stage_objective', 0x9e346f, 0x108, 'type 18 waits for an objective'),
    ('minigame_stage_inline', 0x9e358a, 0x253,
     'types 9 and 21-24 wait on outside state; 2 and 12 finish when the local player interacts'),
    ('minigame_stage_new_puzzles', 0x9e32d4, 0xbb,
     'types 31, 29 and 32 (with 5): puzzle updates called with (manager, state, stage block, entity, dt, ...)'),
    ('minigame_stage_new_puzzle_30', 0x9e38c7, 0x1f, 'type 30: puzzle update 9F2400, then the shared tail'),
]
POOLED = [
    ('minigame_pool_cache', 0x9e19a3, 0x27, 'the pooled record for stage i is cached at instance+0x410+i*8'),
    ('minigame_pool_store', 0x9e1de0, 0x8, 'a drawn pool record is stored in that cache'),
]
VARIANT = [
    ('minigame_arrow_variant_case', 0x9e3087, 0x21, 'type 28 updates through 9E7E50 with stage+0x108'),
    ('minigame_arrow_variant', 0x9e7e50, 0x39b,
     'second arrow update: progress +0, error timer +0x24, input gate +0x28, the same controls and finish +0x110'),
]
SEND = [
    ('minigame_stage_complete_send', 0xc687a0, 0x60,
     'send stub: (unused, entity key, stage index) -> 86A0897B to the host'),
]


def lua_bytes(data):
    return "'" + ''.join('\\%03d' % x for x in data) + "'"


def entry(span, data):
    name, start, length, why = span
    for page in range(start & ~0xfff, start + length, 0x1000):
        assert any(data[page:page + 0x1000]), '%s: page 0x%x not captured' % (name, page)
    chunk = data[start:start + length]
    return [' -- ' + why, " {name='%s',rva=0x%x,bytes=%s}," % (name, start, lua_bytes(chunk))]


def main():
    data = IMAGE.read_bytes()
    pe = struct.unpack_from('<I', data, 60)[0]
    assert struct.unpack_from('<I', data, pe + 8)[0] == IMAGE_STAMP, 'not the 26926980 game.dll image'
    head = ['-- Generated by tools/make_terminal_stage_guards.py from the build 26926980 game.dll image.']
    lines = head + ['-- Code witnesses for the arrow-code path of src/terminal.lua.', 'return {']
    for span in GUARDS:
        lines += entry(span, data)
    lines.append('}')
    GUARDS_OUT.write_text('\n'.join(lines) + '\n')
    lines = head + ['-- Code witnesses for the puzzle-stage path of src/terminal.lua.', 'return {required={']
    for group, spans in (('required', REQUIRED), ('pooled', POOLED), ('variant', VARIANT), ('send', SEND)):
        if group != 'required':
            lines.append('},%s={' % group)
        for span in spans:
            lines += entry(span, data)
    lines.append('}}')
    STAGE_OUT.write_text('\n'.join(lines) + '\n')
    print(GUARDS_OUT, len(GUARDS), 'witnesses')
    print(STAGE_OUT, len(REQUIRED) + len(POOLED) + len(VARIANT) + len(SEND), 'witnesses')


if __name__ == '__main__':
    main()
