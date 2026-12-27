from pathlib import Path
import struct, json
base=Path(__file__).resolve().parents[1]
build=base
modules={
    '420000000524543B':build/'sysmodules/omnirec-donor/omnirec-donor.nsp',
    '420000000524543A':build/'sysmodules/sys-omnirec/out/nintendo_nx_arm64_armv8a/release/sys-omnirec.nsp',
    '420000000524543C':build/'sysmodules/omnirec-launch/omnirec-launch.nsp',
}
version=(base/'VERSION').read_text().strip()
major,minor,patch=map(int,version.split('.'))
out=base.parent/f'OmniRec-v{version}-23.6.0'
def write(name,data):
    path=out/name
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_bytes(data)
    assert path.read_bytes()==data
    print(name,len(data))
def stage():
    for title,path in modules.items():
        b=path.read_bytes()
        assert b[:4]==b'PFS0'
        count,n=struct.unpack_from('<II',b,4)
        table=16+24*count
        files={}
        for i in range(count):
            offset,length,idx=struct.unpack_from('<QQI',b,16+i*24)
            name=b[table+idx:].split(b'\0',1)[0]
            files[name]=b[table+n+offset:table+n+offset+length]
        assert files[b'main'][:4]==b'NSO0'
        npdm=files[b'main.npdm']
        aci=npdm.index(b'ACI0')
        assert struct.unpack_from('<Q',npdm,aci+16)[0]==int(title,16)
        # PM assigns the resource group from the program type, independently of the memory pool.
        off,size=struct.unpack_from('<II',npdm,aci+0x30)
        caps=struct.iter_unpack('<I',npdm[aci+off:aci+off+size])
        types=[(cap>>14)&7 for (cap,) in caps if (cap&0x3fff)==0x1fff]
        assert types==[2 if title.endswith('B') else 0], (title,types)
        assert struct.unpack_from('<I',npdm,0x18)[0]==(major<<16)|(minor<<8)|patch
        assert npdm[0x20:0x30].split(b'\0')[0]==path.stem.encode()
        assert b'omrec' in npdm and b'sftap' not in npdm
        write(f'atmosphere/contents/{title}/exefs.nsp',b)
    write('atmosphere/contents/420000000524543B/flags/boot2.flag',b'')
    write('atmosphere/contents/420000000524543C/flags/boot2.flag',b'')
    managed_tid='420000000524543B'
    # ovl-sysmodules groups graceful services as Dynamic. Keep the no-kill
    # policy so a busy recorder can refuse shutdown.
    metadata=dict(name="OmniRec",tid=managed_tid,requires_reboot=True,shutdown_service="omrec",shutdown_cmd=26,version=version)
    write(f'atmosphere/contents/{managed_tid}/toolbox.json',(json.dumps(metadata,indent=2)+chr(10)).encode())
    overlay=(build/'overlay/OmniRec.ovl').read_bytes()
    assert overlay[16:20]==b'NRO0'
    nacp=(build/'overlay/OmniRec.nacp').read_bytes()
    assert nacp in overlay and nacp.startswith(b'OmniRec\0')
    for i in range(16):
        author=nacp[0x300*i+0x200:0x300*(i+1)].split(b"\0")[0].decode()
        assert author==("忘忧" if i in (13,14) else "dokiss")
    assert nacp[0x3060:0x3070].split(b'\0')[0]==version.encode()
    aset=struct.unpack_from('<I',overlay,0x18)[0]
    assert overlay[aset:aset+4]==b'ASET' and overlay.endswith(b'ULTR')
    rel,length,nrel,nlen=struct.unpack_from('<4Q',overlay,aset+8)
    assert overlay[aset+rel:aset+rel+length]==(base/'overlay/icon.jpg').read_bytes()
    assert overlay[aset+nrel:aset+nrel+nlen]==nacp
    import hashlib,re
    codes=re.findall(r'"([a-z-]+)"',(base/'common/hud_language.h').read_text().split('supported[]=')[1].split(';')[0])
    labels=[]
    english=json.loads((base/'lang/en.json').read_text())
    for code in codes:
        data=(base/'lang'/f'{code}.json').read_bytes()
        pack=json.loads(data)
        assert pack.keys()==english.keys()
        for k,v in pack.items():
            assert v and v.count('{n}')==k.count('{n}'), (code,k)
            assert sorted(c for c in k if ord(c)>=0xe000 and ord(c)<=0xf8ff)==sorted(c for c in v if 0xe000<=ord(c)<=0xf8ff),(code,k)
        labels.append([pack[k] for k in ('Saving','Saved','Save failed','No frames','Cancelled')])
        write(f'config/OmniRec/lang/{code}.json',data)
    digest=hashlib.sha256(json.dumps([codes,labels]).encode()).hexdigest()
    assert digest in (base/'common/hud/hud_labels.h').read_text().splitlines()[0], 'Run tools/hud_labels.py'
    write('switch/.overlays/OmniRec.ovl',overlay)
    assert set((out/'atmosphere/contents').glob('*/flags/boot2.flag'))=={
        out/f'atmosphere/contents/420000000524543{suffix}/flags/boot2.flag' for suffix in 'BC'}
    print('Verified TIDs, boot flag, program names, IPC, version, ULTR, icon and NACP')
stage()
