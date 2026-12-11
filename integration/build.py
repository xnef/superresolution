#!/usr/bin/env python3
import argparse
import hashlib
import os
import pathlib
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent
STOCK = 'super_resolution-neoforge-1.21..1.21.1-0.9.3-alpha.1+opengl.jar'
PIN = '54aac1b9e23586a6a75d4d9b2d541a9980f95209dde27a0d4b971a49f3ec3e30addf5a501082c2619f05328d5908456e678620514838efefdd45a44808b2809f'
ENTRY = 'assets/super_resolution/d4r/libsr_d4r.so'

def sha(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha512').hexdigest()

def main():
    p = argparse.ArgumentParser()
    p.add_argument('--upstream', type=pathlib.Path, default=ROOT.parent / STOCK)
    p.add_argument('--output', type=pathlib.Path, required=True)
    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument('--native', type=pathlib.Path)
    g.add_argument('--java-only', action='store_true', help='compile and verify bytecode without producing a distributable JAR')
    p.add_argument('--fsr4-native', type=pathlib.Path, help='include the native FSR4Up JNI bridge and Vulkan provider')
    p.add_argument('--fsr4-provider', type=pathlib.Path,
                   default=ROOT.parent / 'fsr4up-vk/build/amd_fidelityfx_upscaler_vk.so')
    a = p.parse_args()
    if a.fsr4_native and not a.native:
        p.error('--fsr4-native requires --native for the combined D4R/FSR4Up build')
    if sha(a.upstream) != PIN:
        p.error('upstream JAR digest mismatch')
    if a.output.exists():
        p.error('refusing to overwrite an existing output')
    if a.native and not a.native.is_file():
        p.error('JNI library not found')
    if a.native and a.native.read_bytes()[:4] != b'\x7fELF':
        p.error('JNI library is not an ELF file')
    if a.java_only and a.output.parent.resolve() == ROOT.parent:
        p.error('Java-only artifact must stay outside the project root')
    java = pathlib.Path(os.environ.get('JAVA_HOME', '/usr/lib/jvm/openjdk21')) / 'bin'
    flags = ['--add-exports', 'java.base/jdk.internal.org.objectweb.asm=ALL-UNNAMED']
    with tempfile.TemporaryDirectory(prefix='sr-d4r-build-') as tmp, zipfile.ZipFile(a.upstream) as source:
        tmp = pathlib.Path(tmp)
        dependencies = []
        libraries = pathlib.Path.home() / '.local/share/PrismLauncher/libraries'
        for name in ('org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar', 'org/joml/joml/1.10.5/joml-1.10.5.jar'):
            local = libraries / name
            if not local.is_file():
                local = tmp / pathlib.Path(name).name
                urllib.request.urlretrieve('https://libraries.minecraft.net/' + name, local)
            dependencies.append(local)
        nested = tmp / 'lwjgl-vulkan.jar'
        nested.write_bytes(source.read('META-INF/jarjar/lwjgl-vulkan-3.3.4.jar'))
        dependencies.append(nested)
        classes = tmp / 'classes'
        tools = tmp / 'tools'
        subprocess.run([java / 'javac', '--release', '21', '-cp', os.pathsep.join(map(str, [a.upstream, *dependencies])),
                        '-d', classes, *sorted((ROOT / 'java').rglob('*.java'))], check=True)
        subprocess.run([java / 'javac', *flags, '-d', tools, ROOT / 'PatchJar.java'], check=True)
        subprocess.run([java / 'java', *flags, '-cp', tools, 'PatchJar', a.upstream, classes], check=True)
        overlay = {c.relative_to(classes).as_posix(): c.read_bytes() for c in sorted(classes.rglob('*.class'))}
        if a.native:
            engine = a.native.with_name('libd4r_engine.so')
            if a.native.name != 'libsr_d4r.so' or engine.read_bytes()[:4] != b'\x7fELF':
                raise ValueError('Package libsr_d4r.so alongside the matching libd4r_engine.so')
            overlay[ENTRY] = a.native.read_bytes()
            overlay[ENTRY.replace('libsr_d4r.so', engine.name)] = engine.read_bytes()
            for name in ('LICENSE', 'NOTICE'):
                overlay[f'META-INF/d4r/{name}'] = (ROOT.parent / 'd4r' / name).read_bytes()
        if a.fsr4_native:
            for name, path in (('libsr_fsr4up.so', a.fsr4_native),
                               ('amd_fidelityfx_upscaler_vk.so', a.fsr4_provider)):
                data = path.read_bytes()
                if not data.startswith(b'\x7fELF\x02\x01') or data[18:20] != b'\x3e\x00':
                    raise ValueError(f'Native FSR 4 dependency must be an x86-64 ELF: {path}')
                overlay[f'assets/super_resolution/fsr4up/{name}'] = data
            for name in ('LICENSE', 'THIRD_PARTY_NOTICES.md'):
                overlay[f'META-INF/fsr4up/{name}'] = (ROOT.parent / 'fsr4up-vk' / name).read_bytes()
        for name in source.namelist():
            if name.upper().startswith('META-INF/') and name.upper().endswith(('.SF', '.RSA', '.DSA', '.EC')):
                raise ValueError(f'Cannot modify this signed archive: {name}')
        target = tmp / 'staged.jar'
        with zipfile.ZipFile(target, 'x', compression=zipfile.ZIP_DEFLATED) as out:
            for i in source.infolist():
                if i.filename not in overlay:
                    out.writestr(i, source.read(i))
            for name, data in overlay.items():
                out.writestr(name, data)
        import sys
        subprocess.run([sys.executable, ROOT / 'test_artifact.py', target, '-v'], check=True)
        if a.native:
            probe = tmp / 'probe'
            subprocess.run([java / 'javac', '-cp', target, '-d', probe, ROOT / 'D4rPackagedProbe.java'], check=True)
            subprocess.run([java / 'java', '-Xcheck:jni', '-cp', os.pathsep.join(map(str, [probe, target])),
                            'io.homo.superresolution.common.upscale.algo.d4r.D4rPackagedProbe'], check=True)
        if a.fsr4_native:
            probe = tmp / 'fsr4-probe'
            subprocess.run([java / 'javac', '-cp', target, '-d', probe, ROOT / 'Fsr4UpPackagedProbe.java'], check=True)
            subprocess.run([java / 'java', f'-Djava.io.tmpdir={tmp}', '-Xcheck:jni', '-cp', os.pathsep.join(map(str, [probe, target])),
                            'io.homo.superresolution.common.upscale.algo.fsr4up.Fsr4UpPackagedProbe'], check=True)
        a.output.parent.mkdir(parents=True, exist_ok=True)
        with a.output.open('xb') as f, target.open('rb') as src:
            shutil.copyfileobj(src, f)
        if sha(a.output) != sha(target):
            raise RuntimeError('output readback digest did not match')
        print(f'{a.output}  {sha(a.output)}')

if __name__ == '__main__':
    main()
