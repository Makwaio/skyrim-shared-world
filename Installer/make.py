"""Makes SkyrimTogether-Installer.exe, the one file that players download.

  py -3 make.py --map 23 --programs <folder> --base <SkyrimTogether-1.8.4-windows-x64.zip> --library <versionlib-1-7-104-0.bin>
                --save <STR_Start.ess> --server <folder with server.txt and password.txt> --inno <folder with ISCC.exe> --out <folder>

--programs  SkyrimTogether.exe, SkyrimTogetherServer.exe and STServer.dll of this version, and if they changed also TPProcess.exe,
            EarlyLoad.dll or anything else that is in Data\\SkyrimTogetherReborn. Other files in that folder are left alone.
--base      the official release this version is built on: everything that isn't in --programs comes from it
--library   the Address Library by meh321 for the Skyrim version this is made for, unchanged
--server    leave it out and the players are asked for a join code or an address
Needs Visual Studio (or mingw-w64) for the start program and Inno Setup 6 for the installer."""
import argparse, hashlib, os, re, shutil, subprocess, sys, zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
MOD = 'SkyrimTogetherReborn'
PROGRAMS = ['SkyrimTogether.exe', 'SkyrimTogetherServer.exe', 'STServer.dll']
MAYBE = ['TPProcess.exe', 'EarlyLoad.dll']


def stop(text):
    sys.exit('STOP: ' + text)


def run(command, **options):
    done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace', **options)
    if done.returncode:
        stop(f'{command if isinstance(command, str) else command[0]} failed:\n{done.stdout[-3000:]}')
    return done.stdout


def build_play(out):
    """The program behind the desktop icon"""
    work = out / 'play'
    work.mkdir(parents=True, exist_ok=True)
    exe = work / 'Play Skyrim Together.exe'
    libraries = ['comctl32', 'version', 'crypt32', 'ole32', 'shell32', 'user32', 'gdi32', 'advapi32', 'uuid']
    if os.name == 'nt':
        where = Path(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)')) / 'Microsoft Visual Studio/Installer/vswhere.exe'
        studio = run([str(where), '-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath']).strip()
        lines = [f'call "{studio}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul', f'cd /d "{HERE / "play"}"',
                 f'rc /nologo /fo "{work}\\play.res" play.rc || exit /b 1',
                 f'cl /nologo /std:c++20 /EHsc /O1 /MT /W3 /DUNICODE /D_UNICODE play.cpp /Fo"{work}\\\\" /Fe"{exe}" "{work}\\play.res" /link /SUBSYSTEM:WINDOWS /MANIFEST:NO '
                 + ' '.join(l + '.lib' for l in libraries)]
        (work / 'build.bat').write_text('@echo off\n' + '\n'.join(lines) + '\n')
        print(run(['cmd', '/c', str(work / 'build.bat')]).strip())
    else:
        run(['x86_64-w64-mingw32-windres', 'play.rc', '-O', 'coff', '-o', str(work / 'play.res')], cwd=HERE / 'play')
        run(['x86_64-w64-mingw32-g++', '-std=c++20', '-O2', '-s', '-municode', '-mwindows', '-static', 'play.cpp', str(work / 'play.res'), '-o', str(exe)] + ['-l' + l for l in libraries], cwd=HERE / 'play')
    return exe


def main():
    parse = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parse.add_argument('--map', type=int, required=True, help='the number of this update')
    for name in ('programs', 'base', 'library', 'save', 'inno', 'out'):
        parse.add_argument('--' + name, type=Path, required=True)
    parse.add_argument('--server', type=Path)
    parse.add_argument('--fast', action='store_true', help='a bigger file, for testing')
    parse.add_argument('--anyversion', action='store_true', help="for testing: don't check that the programs are this update")
    parse.add_argument('--wine', help='the command that runs ISCC.exe where this is not Windows')
    a = parse.parse_args()

    out = a.out.resolve()
    stage = out / 'stage'
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)

    with zipfile.ZipFile(a.base) as base:
        for name in base.namelist():
            if name.startswith('/') or '..' in name or ':' in name:
                stop('strange name in the base zip: ' + name)
        base.extractall(stage)
    mod = stage / MOD
    for name in PROGRAMS + MAYBE:
        source = a.programs / name
        if source.exists():
            shutil.copyfile(source, mod / name)
        elif name in PROGRAMS:
            stop(f'{source} is missing')
    if not a.anyversion:
        for name in ('SkyrimTogether.exe', 'STServer.dll'):
            if b'-map%d\0' % a.map not in (mod / name).read_bytes():
                stop(f'{name} is not update {a.map}')

    found = re.fullmatch(r'versionlib-(\d+)-(\d+)-(\d+)-(\d+)\.bin', a.library.name) or stop('--library has to keep its own name')
    library = '-'.join(found.groups())
    (stage / 'SKSE/Plugins').mkdir(parents=True)
    shutil.copyfile(a.library, stage / 'SKSE/Plugins' / a.library.name)

    install = mod / 'install'
    install.mkdir()
    shutil.copyfile(a.save, install / 'STR_Start.ess')
    shutil.copyfile(HERE.parent / 'LICENSE', install / 'LICENSE.txt')
    if a.server:
        for name in ('server.txt', 'password.txt'):
            text = (a.server / name).read_text(encoding='utf-8-sig').strip()
            (install / name).write_text(text, newline='')
    shutil.copyfile(build_play(out), mod / 'Play Skyrim Together.exe')

    # Nothing that antivirus programs trip over, and nothing that isn't for players
    for path in stage.rglob('*'):
        if path.suffix.lower() in ('.bat', '.cmd', '.ps1', '.vbs', '.js1', '.pdb', '.key', '.dmp', '.log', '.account', '.character'):
            stop(f'{path} does not belong in the download')

    command = [str(a.inno / 'ISCC.exe'), '/Qp', f'/DStage={stage}', f'/DOut={out}', f'/DVersion=1.8.4-map{a.map}', f'/DFileVersion=1.8.4.{a.map}',
               f'/DGameVersion={library.replace("-", ".")}', f'/DLibraryVersion={library}', str(HERE / 'SkyrimTogether.iss')]
    if a.fast:
        command.insert(1, '/DFast')
    if a.wine:
        command = [a.wine] + [re.sub(r'(^|=)(/(?:root|home|tmp|mnt))', r'\1Z:\2', c) for c in command]
        command[1] = 'Z:' + str(a.inno / 'ISCC.exe')
    print(run(command).strip()[-1500:])

    made = out / 'SkyrimTogether-Installer.exe'
    print(made, made.stat().st_size, 'bytes, sha256', hashlib.sha256(made.read_bytes()).hexdigest())


if __name__ == '__main__':
    main()
