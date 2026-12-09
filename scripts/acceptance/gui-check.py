#!/usr/bin/env python3
"""Exercise the installed desktop entry, MIME handler and Save As as a normal user."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess
import time

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--output',type=Path,required=True)
p.add_argument('--fixture',type=Path,required=True)
p.add_argument('--phase',required=True)
p.add_argument('--profile',type=Path)
a=p.parse_args()
if os.geteuid()==0:
 raise SystemExit('GUI checks must run as an unprivileged user')
a.output.mkdir(parents=True,exist_ok=True)
profile=a.profile or a.output/'profile'
profile.mkdir(parents=True,exist_ok=True)
env=os.environ.copy()
env.update(QT_QPA_PLATFORM='xcb', SSQ_DEVICE_SCAN='manual', LANG='en_US.UTF-8', LANGUAGE='en_US',
           XDG_CONFIG_HOME=str(profile/'config'), XDG_CACHE_HOME=str(profile/'cache'),
           XDG_DATA_HOME=str(profile/'data'), XDG_STATE_HOME=str(profile/'state'), GIO_USE_VFS='local', GTK_USE_PORTAL='0')
for key in ('XDG_CONFIG_HOME','XDG_CACHE_HOME','XDG_DATA_HOME','XDG_STATE_HOME'):
 Path(env[key]).mkdir(parents=True,exist_ok=True)
log=a.output/'gui.log'
checks={}
observations={}

def call(cmd,accept=(0,),timeout=30):
 r=subprocess.run(cmd,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=timeout)
 with log.open('a') as f:
  f.write('$ '+' '.join(str(x) for x in cmd)+'\n'+r.stdout+'\nexit='+str(r.returncode)+'\n')
 if r.returncode not in accept:
  raise RuntimeError(f'{cmd[0]} exited {r.returncode}: {r.stdout[-1000:]}')
 return r.stdout.strip()

def wait_window(marker,seconds=15):
 deadline=time.monotonic()+seconds
 while time.monotonic()<deadline:
  found=call(['xdotool','search','--onlyvisible','--name',marker],accept=(0,1)).splitlines()
  if found:
   w=found[-1]
   title=call(['xdotool','getwindowname',w])
   pid=int(call(['xdotool','getwindowpid',w]))
   uid_line=next(l for l in Path(f'/proc/{pid}/status').read_text().splitlines() if l.startswith('Uid:'))
   assert int(uid_line.split()[1])==os.geteuid(), 'application is not running as the test user'
   observations[marker]={'window':w,'title':title,'pid':pid,'uid':os.geteuid()}
   return w,pid
  time.sleep(.2)
 raise RuntimeError('No application window for '+marker)

def close_window(window,pid):
 call(['xdotool','windowfocus','--sync',window])
 call(['xdotool','key','--clearmodifiers','ctrl+q'])
 deadline=time.monotonic()+10
 while time.monotonic()<deadline:
  try:
   status=Path(f'/proc/{pid}/status').read_text()
  except FileNotFoundError:
   return
  if '\nState:\tZ' in status:
   return
  time.sleep(.1)
 raise RuntimeError('Application did not close normally with Ctrl+Q')

def launch(cmd,marker):
 with log.open('a') as f:
  subprocess.run(cmd,env=env,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 return wait_window(marker)

def stop(pid):
 try:
  os.kill(pid,signal.SIGTERM)
 except ProcessLookupError:
  return
 deadline=time.monotonic()+5
 while Path(f'/proc/{pid}').exists() and time.monotonic()<deadline:
  try:
   if '\nState:\tZ' in Path(f'/proc/{pid}/status').read_text(): return
  except FileNotFoundError: return
  time.sleep(.1)
 if Path(f'/proc/{pid}').exists():
  os.kill(pid,signal.SIGKILL)

fixture=a.output/f'SSQ {a.phase} input.ssq'
fixture.write_bytes(a.fixture.read_bytes())
saved=a.output/f'SSQ {a.phase} saved.ssq'
try:
 call(['desktop-file-validate','/usr/share/applications/com.infodatek.signalsquirrel.desktop'])
 mime=call(['gio','info','--attributes=standard::content-type',str(fixture)])
 assert 'standard::content-type: application/x-signalsquirrel' in mime,mime
 checks['mime_registration']=True
 marker=fixture.stem
 window,pid=launch(['gio','launch','/usr/share/applications/com.infodatek.signalsquirrel.desktop',str(fixture)],marker)
 checks['desktop_entry_launch']=True
 call(['xdotool','windowfocus','--sync',window])
 call(['xdotool','key','--clearmodifiers','ctrl+shift+s'])
 deadline=time.monotonic()+10
 dialog=None
 while time.monotonic()<deadline:
  windows=call(['xdotool','search','--onlyvisible','--pid',str(pid)],accept=(0,1)).splitlines()
  for w in windows:
   title=call(['xdotool','getwindowname',w])
   if w!=window and 'save' in title.lower():
    dialog=w
    break
  if dialog: break
  time.sleep(.2)
 assert dialog, 'Save As dialog did not open'
 call(['xdotool','windowfocus','--sync',dialog])
 call(['xdotool','key','--clearmodifiers','ctrl+a'])
 call(['xdotool','type','--clearmodifiers','--delay','1',str(saved)])
 call(['xdotool','key','--clearmodifiers','Return'])
 deadline=time.monotonic()+10
 while not saved.exists() and time.monotonic()<deadline:
  time.sleep(.2)
 assert saved.exists(), 'Save As did not write the measurement file'
 before=json.loads(fixture.read_text())
 after=json.loads(saved.read_text())
 assert after['format']=='signalsquirrel'
 assert len(after['points'])==len(before['points'])
 assert after.get('floorPlan'), 'floor plan not preserved'
 for old,new in zip(before['points'],after['points']):
  assert (old['x'],old['y'])==(new['x'],new['y'])
  assert [(s['bssid'],s['ssid'],s['signal']) for s in old['samples']]==[(s['bssid'],s['ssid'],s['signal']) for s in new['samples']]
 checks['survey_save']=True
 close_window(window,pid)
 association=call(['gio','mime','application/x-signalsquirrel'])
 assert 'com.infodatek.signalsquirrel.desktop' in association, association
 window,pid=launch(['gio','open',str(saved)],saved.stem)
 checks['file_association_launch']=True
 checks['survey_reopen']=True
 close_window(window,pid)
 checks['unprivileged']=True
 report={'schema':1,'phase':a.phase,'mode':'container-x11','uid':os.geteuid(),
         'binary_sha256':hashlib.sha256(Path('/usr/bin/signalsquirrel').read_bytes()).hexdigest(),
         'checks':checks,'windows':observations,
         'saved_survey':saved.name,'saved_survey_sha256':hashlib.sha256(saved.read_bytes()).hexdigest(),
         'coverage_limits':['virtual X11 display; no physical Wi-Fi or full desktop-shell menu test']}
 (a.output/'gui-result.json').write_text(json.dumps(report,indent=2)+'\n')
 print(json.dumps(report,indent=2))
except BaseException:
 if log.exists(): print(log.read_text()[-7000:],flush=True)
 for observed in observations.values():
  stop(observed['pid'])
 raise
