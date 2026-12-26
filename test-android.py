"""Compile real PDF provider objects for both supported Android ABIs and Java.

Needs the Android SDK/NDK and prepared Cairo headers. No emulator, device or print service is used.
"""
from pathlib import Path
import os, subprocess, tempfile

root = Path(__file__).resolve().parents[2]
sdk = Path(os.environ.get('ANDROID_HOME', str(Path.home()/'Android/Sdk')))
ndk = sdk/'ndk/28.2.13676358/toolchains/llvm/prebuilt/linux-x86_64/bin'
with tempfile.TemporaryDirectory(prefix='pdf-android-') as scratch:
    scratch = Path(scratch)
    for abi, compiler in [('arm64-v8a', 'aarch64-linux-android21-clang'), ('armeabi-v7a', 'armv7a-linux-androideabi21-clang')]:
        deps = Path(os.environ.get('ZIRAN_ANDROID_DEPS', root / 'build/android-deps'))
        for name in ['android', 'rules', 'art', 'reader']:
            subprocess.run([str(ndk/compiler), '-std=c99', '-D_POSIX_C_SOURCE=200809L',
                            '-Wall', '-Wextra', '-Werror', '-Isrc', '-Imodules/host',
                            '-I', deps / abi / 'include/cairo', '-c', f'modules/pdf/{name}.c',
                            '-o', scratch / f'{abi}-{name}.o'], cwd=root, check=True)
        print(f'{abi}: C99 PDF provider, reader, rules and illustration core objects passed')
    classes = scratch/'classes'; classes.mkdir()
    subprocess.run(['javac', '-Xlint:all', '-Werror', '-cp', str(sdk/'platforms/android-35/android.jar'), '-d', str(classes), 'modules/pdf/java/Pdf.java'], cwd=root, check=True)
    print('Android Java: supplied-font painter, bitmap codec bridge and PDF provider compiled')
