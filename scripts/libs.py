"""Extract verified Homebrew bottles locally for Espressif QEMU on Apple Silicon."""
import hashlib, json, pathlib, subprocess
root = pathlib.Path('.tools')
lib = root / 'lib'
lib.mkdir(exist_ok=True)
def fetch(url):
    return subprocess.check_output(['curl','-fsSL','--retry','2','-H','Authorization: Bearer QQ==',url])
for name in ['pixman','libgpg-error','libgcrypt','sdl2-compat','sdl3','gettext']:
    if (root/name).exists(): continue
    print(name, flush=True)
    info = json.loads(fetch(f'https://formulae.brew.sh/api/formula/{name}.json'))
    files = info['bottle']['stable']['files']
    entry = next(files[k] for k in ('arm64_sequoia','arm64_tahoe','arm64_sonoma') if k in files)
    data = fetch(entry['url'])
    if hashlib.sha256(data).hexdigest() != entry['sha256']:
        raise RuntimeError(name)
    subprocess.run(['tar','xz','-C',str(root),'-f','-'],input=data,check=True)
    for path in (root/name).glob('*/lib/*.dylib'):
        (lib/path.name).unlink(missing_ok=True)
        (lib/path.name).symlink_to('../'+str(path.relative_to(root)))
