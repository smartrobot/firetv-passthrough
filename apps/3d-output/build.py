#!/usr/bin/env python3
"""Build the dependency-free output control APK with Android SDK tools and a local signing key."""
import argparse
from pathlib import Path
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument('--tools', type=Path, required=True, help='Android build-tools directory')
parser.add_argument('--android-jar', type=Path, required=True)
args = parser.parse_args()
tools = args.tools.resolve()
android = args.android_jar.resolve()
out = ROOT / '.build'
out.mkdir(exist_ok=True)
classes = out / 'classes'
classes.mkdir(exist_ok=True)

def run(*command):
    subprocess.run([str(c) for c in command], check=True, cwd=ROOT)

run(tools / 'aapt2', 'compile', '--dir', ROOT / 'res', '-o', out / 'resources.zip')
run(tools / 'aapt2', 'link', '-o', out / 'resources.apk', '-I', android,
    '--manifest', ROOT / 'AndroidManifest.xml', out / 'resources.zip')
run('javac', '--release', '8', '-classpath', android,
    '-d', classes, *sorted((ROOT / 'src').rglob('*.java')))
class_files = sorted(classes.rglob('*.class'))
run(tools / 'd8', '--min-api', '26', '--lib', android, '--output', out, *class_files)
with zipfile.ZipFile(out / 'resources.apk') as source, zipfile.ZipFile(out / 'unsigned.apk', 'w') as dest:
    for item in source.infolist():
        dest.writestr(item, source.read(item.filename))
    dest.write(out / 'classes.dex', 'classes.dex')
run(tools / 'zipalign', '-f', '4', out / 'unsigned.apk', out / 'aligned.apk')
key = ROOT / 'local' / 'preview.jks'
key.parent.mkdir(exist_ok=True)
if not key.exists():
    run('keytool', '-genkeypair', '-keystore', key, '-storepass', 'android',
        '-keypass', 'android', '-alias', 'preview', '-keyalg', 'RSA', '-keysize', '2048',
        '-validity', '10000', '-dname', 'CN=3D Output Local Preview')
    key.chmod(0o600)
apk = out / '3d-output-0.4-experimental.apk'
run(tools / 'apksigner', 'sign', '--ks', key, '--ks-pass', 'pass:android',
    '--key-pass', 'pass:android', '--out', apk, out / 'aligned.apk')
run(tools / 'apksigner', 'verify', '--verbose', apk)
print(apk)
