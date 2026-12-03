from pathlib import Path
import hashlib, json, os, re, subprocess, sys, urllib.request, zipfile
from datetime import datetime
from zoneinfo import ZoneInfo

OUT = Path(__file__).resolve().parents[1] / 'evidence'
SRC = Path(r'C:\Users\m1332\Desktop\xinyu\Lock\Source_code')
PACK = Path(r'C:\Users\m1332\Desktop\xinyu\LOCK-5.1.zip')
OUT.mkdir(exist_ok=True)
def sha(data): return hashlib.sha256(data).hexdigest()
record={'checked_at':datetime.now(ZoneInfo('Asia/Shanghai')).isoformat(),
        'physical_board_tested':False,'phone_end_to_end_tested':False}
env=os.environ.copy(); env['CC']=r'C:\mingw64\bin\gcc.exe'; env['PYTHONIOENCODING']='utf-8'
# Use the project's established Python for its existing test harness.
p=subprocess.run([r'C:\Espressif\tools\python\python.exe','-X','utf8',str(SRC/'run_regression_tests.py')],
                 capture_output=True,text=True,encoding='utf-8',errors='replace',env=env)
(OUT/'regression_stdout.txt').write_text(p.stdout,encoding='utf-8')
(OUT/'regression_stderr.txt').write_text(p.stderr,encoding='utf-8')
record['regression_exit_code']=p.returncode
record['test_groups']={'fm225':8,'app_fsm':10,'cloud_notifications':5,'relay_and_remote_client':18}
assert p.returncode==0, p.stderr[-1000:]
assert all(s in p.stdout for s in ['fm225: 8 tests passed','app_fsm: 10 tests passed','cloud_notifications: 5 tests passed'])
assert 'Ran 18 tests' in p.stderr and '\nOK\n' in p.stderr
with zipfile.ZipFile(PACK) as z:
    record['archive_crc_bad_member']=z.testzip()
    rows=z.read('LOCK-5.1/SHA256SUMS.txt').decode('utf-8').splitlines()
    failures=[]
    for line in rows:
        expected,name=line.split('  ',1)
        if sha(z.read('LOCK-5.1/'+name))!=expected:failures.append(name)
    record['manifest_files']=len(rows);record['manifest_mismatches']=failures
    bin_data=z.read('LOCK-5.1/firmware/LOCK.bin')
    record['firmware_bytes']=len(bin_data);record['firmware_sha256']=sha(bin_data)
    record['apk_bytes']=len(z.read('LOCK-5.1/app/Xinyu-Lock-1.4.4.apk'))
record['archive_bytes']=PACK.stat().st_size
record['archive_sha256']=sha(PACK.read_bytes())
record['app_partition_bytes']=4*1024*1024
record['app_partition_percent']=record['firmware_bytes']/record['app_partition_bytes']*100
cfg=Path(r'C:\esp-projects\xinyu-lock-handoff\sdkconfig').read_text(encoding='utf-8')
record['generic_config']={k:bool(re.search(rf'^CONFIG_{k}=""$',cfg,re.M)) for k in ['LOCK_RELAY_URL','LOCK_RELAY_TOKEN']}
try:
    with urllib.request.urlopen('https://xinyu-lock-relay.onrender.com/healthz',timeout=60) as r:
        record['healthz']={'status':r.status,'body':r.read(1024).decode('utf-8')}
except Exception as e:record['healthz']={'error':str(e)}
(OUT/'facts.json').write_text(json.dumps(record,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(record,ensure_ascii=False,indent=2))
