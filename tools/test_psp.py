#!/usr/bin/env python3
"""Run actual EBOOT.PBP in PPSSPPHeadless; no claims about physical PSP hardware."""
from pathlib import Path
import argparse, subprocess, shutil, json, time
ROOT=Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser();p.add_argument('--emulator',required=True);p.add_argument('--modes',nargs='+',default=['boot','detail','search','library','selftest','player','resume']);a=p.parse_args()
 results=[]
 for mode in a.modes:
  run=ROOT/'test-runs'/mode
  if run.exists():shutil.rmtree(run)
  run.mkdir(parents=True);shutil.copy2(ROOT/'psp-client/EBOOT.PBP',run/'EBOOT.PBP');shutil.copytree(ROOT/'psp-client/assets',run/'assets')
  (run/'autotest.txt').write_text(mode+'\n')
  if mode in ['player','resume']:(run/'capture_video.flag').write_text('1\n')
  image=ROOT/'docs'/f'psp-{mode}.png';log=ROOT/'docs'/f'ppsspp-{mode}.log'
  start=time.monotonic();r=subprocess.run([a.emulator,str(run/'EBOOT.PBP'),'--graphics=software','--timeout=25','--timeout-wall=40','--screenshot-save='+str(image)],cwd=str(run),capture_output=True,text=True,timeout=50)
  output=r.stdout+r.stderr;log.write_text(output)
  ok=r.returncode==0 and 'ANIMORI_BOOT catalog=9' in output and 'ANIMORI_EXIT' in output and image.is_file()
  if mode=='selftest':ok=ok and 'ANIMORI_SELFTEST checks=13 failures=0' in output and 'ANIMORI_AUTHSTATE checks=4 failures=0' in output
  if mode in ['player','resume']:ok=ok and 'ANIMORI_PLAYER_END position=8' in output
  if mode=='search':ok=ok and 'ANIMORI_SEARCH count=1' in output
  if mode=='library':ok=ok and 'ANIMORI_LIBRARY count=1' in output
  row={'mode':mode,'ok':ok,'exit_code':r.returncode,'wall_seconds':round(time.monotonic()-start,3),'log':log.name,'image':image.name};results.append(row);print(json.dumps(row),flush=True)
 (ROOT/'docs/ppsspp-results.json').write_text(json.dumps(results,indent=2)+'\n')
 if not all(r['ok'] for r in results):raise SystemExit(1)
if __name__=='__main__':main()
