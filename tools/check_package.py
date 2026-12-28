"""Inspect a Windows Geode package without running its contents."""
import hashlib
import json
from pathlib import Path
import sys
from zipfile import ZipFile

def inspect(package, source, output):
    manifest = json.loads(source.read_bytes())
    dll = manifest['id'] + '.dll'
    with ZipFile(package) as archive:
        names = archive.namelist()
        if len(set(n.casefold() for n in names)) != len(names):
            raise ValueError('Duplicate archive entries')
        for name in names:
            if name.startswith('/') or ':' in name or '\\' in name or '..' in name.split('/'):
                raise ValueError('Unsafe archive path')
            if name != dll and name.lower().endswith(('.dll','.exe','.cmd','.bat','.ps1','.vbs','.com','.scr')):
                raise ValueError('Unexpected executable')
        meta = json.loads(archive.read('mod.json'))
        if any(meta[k]!=manifest[k] for k in ('id','version','geode','gd')):
            raise ValueError('Manifest mismatch')
        if archive.getinfo(dll).file_size > 128*1024*1024:
            raise ValueError('Oversized DLL')
        data = archive.read(dll)
        if not data.startswith(b'MZ'):
            raise ValueError('Invalid DLL')
        output.write_bytes(data)
    for path in (package, output):
        print(path.name, 'SHA256', hashlib.sha256(path.read_bytes()).hexdigest())

if __name__ == '__main__':
    inspect(*(Path(arg) for arg in sys.argv[1:]))
