#!/usr/bin/env python3
"""Fetch only the published NeoForge input accepted by build.py."""
import json
from pathlib import Path
import urllib.request

from build import PIN, ROOT, STOCK, sha

VERSION = 'bAgFMmeo'
target = ROOT.parent / STOCK
if target.exists():
    if sha(target) != PIN:
        raise SystemExit(f'Existing input has the wrong SHA-512: {target}')
else:
    request = urllib.request.Request(f'https://api.modrinth.com/v2/version/{VERSION}',
                                     headers={'User-Agent': 'SuperResolution-Radeon-source-build/1.0'})
    with urllib.request.urlopen(request, timeout=30) as response:
        version = json.load(response)
    files = [item for item in version['files'] if item['filename'] == STOCK and item['hashes']['sha512'] == PIN]
    if len(files) != 1:
        raise SystemExit('Pinned file does not match the official Modrinth metadata')
    with urllib.request.urlopen(files[0]['url'], timeout=60) as response:
        data = response.read()
    import hashlib
    if hashlib.sha512(data).hexdigest() != PIN:
        raise SystemExit('Downloaded file failed SHA-512 verification')
    with target.open('xb') as f:
        f.write(data)
print(f'Verified retail input: {target}')
