"""Copy one indexed version to a new local directory. No device access."""
from pathlib import Path
import argparse, csv, hashlib, shutil
base=Path(__file__).resolve().parent
p=argparse.ArgumentParser()
p.add_argument('region',choices=['Global','China'])
p.add_argument('version')
p.add_argument('destination',type=Path)
a=p.parse_args()
with (base/'Reports/Files.csv').open(encoding='utf-8-sig') as f:
 rows=[r for r in csv.DictReader(f) if (r['Region'],r['Version'])==(a.region,a.version)]
if not rows: p.error('Unknown release')
for r in rows:
 s=(base/r['ArchivePath']).resolve()
 if base not in s.parents or Path(r['OriginalName']).name!=r['OriginalName'] or hashlib.sha256(s.read_bytes()).hexdigest()!=r['SHA256']: p.error('Invalid path or checksum')
a.destination.mkdir(parents=True,exist_ok=False)
for r in rows:
 print(r['OriginalName'])
 shutil.copyfile(base/r['ArchivePath'],a.destination/r['OriginalName'])
if a.region=='China' and a.version=='4.3.3.1': print('Partial recovery. GPS not verified.')
