#!/usr/bin/env python3
"""Build-time only: download revision-pinned models and verify upstream LFS digests."""
import concurrent.futures, hashlib, json, pathlib, shutil, subprocess, urllib.request
root = pathlib.Path(__file__).resolve().parents[1]
dest = root / '.cache/local-models'
dest.mkdir(parents=True, exist_ok=True)
manifest = root / 'models/local-models.json'
def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()
def prepare(model):
    path = dest / (model['role'] + '.gguf')
    if not (path.exists() and path.stat().st_size == model['bytes'] and digest(path) == model['sha256']):
        partial = path.with_suffix('.gguf.part')
        url = f"https://huggingface.co/{model['repository']}/resolve/{model['revision']}/{model['file']}"
        subprocess.run(['curl', '--fail', '--location', '--retry', '4', '--continue-at', '-', '--output', str(partial), url], check=True)
        if partial.stat().st_size != model['bytes'] or digest(partial) != model['sha256']:
            raise ValueError(f"Model integrity verification failed: {model['role']}")
        partial.replace(path)
    license_path = root / 'models' / (model['role'] + '-LICENSE.txt')
    if not license_path.exists():
        with urllib.request.urlopen(model['licenseUrl'], timeout=60) as response:
            license_path.write_bytes(response.read())
    shutil.copy2(license_path, dest / license_path.name)
    print(f"Verified {model['role']}: {path}", flush=True)
with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
    list(pool.map(prepare, json.loads(manifest.read_text())['models']))
shutil.copy2(manifest, dest / manifest.name)
shutil.copy2(root / 'models/llama-LICENSE.txt', dest / 'llama-LICENSE.txt')
