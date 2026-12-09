"""Guard the native boot split against the pinned mapped capture."""
from pathlib import Path
import hashlib
import json
import sys
from capstone.x86 import X86_OP_IMM
ROOT=Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT.parent/'vm-trace'))
from trace import Image

def prepare():
    image=Image('early')
    want='d6833c90de3b83aee574641e136eb7511cd9a02f2c91b3a85a7b6c4bef5602f1'
    assert hashlib.sha256(image.data).hexdigest()==want
    start,end=0x6d0d80,0x6d156b
    code=image.data[start:end];ins={i.address:i for i in image.cs.disasm(code,start)}
    calls={0x6d0f5c:0x2a37b0,0x6d0fcc:0x7f8950,0x6d0fdb:0x7fb140,0x6d0fe6:0x7ef350,
           0x6d0fee:0x7fd340,0x6d1011:0x7f1910,0x6d101c:0x7f4c60,0x6d102b:0x7f7a30}
    spans=[(0x6d0dbd,0x6d0e02),*[(a,a+5) for a in calls],(0x6d1109,0x6d12fd),
           (0x6d140b,0x6d1414),(0x6d1414,0x6d1549),(0x6d1551,0x6d1555)]
    for a,b in spans: assert a in ins and b in ins and b-a<=512
    for at,target in calls.items():
        i=ins[at];assert i.mnemonic=='call' and i.size==5 and i.operands[0].type==X86_OP_IMM and i.operands[0].imm==target
    assert ins[0x6d110f].op_str=='byte ptr [rip + 0x14f2e2c], cl'
    assert ins[0x6d1564].mnemonic=='ret' and ins[0x6d156a].mnemonic=='int3'
    # Every external branch into replaced interiors must have an explicit
    # preserved entry (the missing-key path lands three bytes into its patch).
    for at,i in ins.items():
        if i.mnemonic.startswith('j') and i.operands[0].type==X86_OP_IMM:
            target=i.operands[0].imm
            for a,b in spans:
                if not a<=at<b and a<target<b: assert target==0x6d140e
    (ROOT/'work/boot_witnesses.h').write_text('/* Local captured boot code, not a redistributable game package. */\n'
        +'static const unsigned char boot_witness[] = {'+','.join(map(str,code))+'};\n')
    evidence={'capture':str(image.path),'capture_sha256':want,'entry':hex(start),'end':hex(end),
        'function_sha256':hashlib.sha256(code).hexdigest(),'patches':[(hex(a),hex(b)) for a,b in spans],
        'registration_calls':{hex(a):hex(b) for a,b in calls.items()},
        'kept':'native allocator/global initialization, native API setup helper, plugin setup, binary-config boot_script selection, epilogue',
        'replaced':'PUC stack accesses, eight PUC registrars, dynamic-config globals, require/init, PUC LuaObject error path',
        'config':'live 0x38-byte rows; value tags 1 boolean, 2 double narrowed to float; deleted and other tags skipped',
        'registration_parity':False,'live_game_installable':False,
        'remaining':'real native registration adapters and plugin VM interface, early installation, timed GC, TLS/errors, native resources'}
    (ROOT/'boot-route-evidence.json').write_text(json.dumps(evidence,indent=2)+'\n')
    print(json.dumps({'patches':len(spans),'registrars':len(calls),'live_game_installable':False}))
if __name__=='__main__':prepare()
