#!/bin/bash
# Re-tune every skill's technique against its targets (see VALIDATION.md).
# Order matters: twisting skills reuse the layout takeoff, chained skills
# are tuned so the next skill can follow them.
set -e
cd "$(dirname "$0")/.."
T=./build/tune
A="python3 tools/apply_tuned.py"
N=${N:-3000}
CONTACT="kneeAbs:0:0.9,tExt:0:0.08,extTime:0.04:0.15,hipExt:-0.6:0.3,leanSpine:-0.5:0.3,armSwing:2.0:3.6,armTime:0.06:0.2,startLean:-1.3:0,startOmega:1:14"
YK_LAYOUT="--speed 4.46 --set 0.startVz=-0.67"   # Yeadon & King 2002 layout touchdown
YK_DOUBLE="--speed 4.83 --set 0.startVz=-0.27"   # Yeadon & King 2002 double layout touchdown

echo "== back_layout"; $T $YK_LAYOUT --n $N --pass back_layout,landing --skill 0 \
  --vars $CONTACT,pikeAngle:5:6.5,flightArch:-0.4:0.1 \
  --targets vz=5.06:0.25,vx=2.75:0.3,Ly=56:6,tc=0.12:0.02,trunk=-5:10 > /tmp/t_layout.txt
tail -12 /tmp/t_layout.txt; $A back_layout /tmp/t_layout.txt startVz=-0.67 > /dev/null
cmake --build build -j4 > /dev/null
LS=$(python3 -c "
import re;t=open('src/tuned_params.inc').read();m=re.search(r'\{\"back_layout\", \{(.*?)\}\},',t);d=dict(re.findall(r'\{\"(\w+)\", ([-0-9.eE]+)\}',m.group(1)))
print(' '.join('--set 0.%s=%s'%(k,v) for k,v in d.items() if k in ('kneeAbs','tExt','extTime','hipExt','leanSpine','armTime','startLean','flightArch','startVz')))")
TW="twistStart:0.02:0.35,armLagTime:0:0.15,wrapTime:0.06:0.25,unwrapLead:0:0.8,pikeAngle:5:6.5,startOmega:6:14,armSwing:2.0:3.6,contactTwist:20:150"
for sk in full_twist:1.0 double_full:2.0; do
  name=${sk%%:*}; tw=${sk##*:}
  echo "== $name"; $T --speed 4.46 $LS --n $N --pass $name,landing --skill 0 --vars $TW \
    --targets vz=5.06:0.3,Ly=56:8,twist=$tw:0.02,somer=1.0:0.1,trunk=-5:15 > /tmp/t_$name.txt
  tail -10 /tmp/t_$name.txt
  $A $name /tmp/t_$name.txt $(echo $LS | sed 's/--set 0\.//g') > /dev/null
done
echo "== back_tuck"; $T $YK_LAYOUT --n $N --pass back_tuck,landing --skill 0 \
  --vars kneeAbs:0.3:0.9,hipExt:-0.6:0.3,armSwing:2.0:3.6,startOmega:4:14,openAngle:3.5:6,tTuck:0.0:0.25,tuckTime:0.1:0.3 --targets vz=3.6:0.3,tc=0.12:0.02,somer=1.0:0.05,trunk=-5:8 > /tmp/t_tuck.txt
tail -10 /tmp/t_tuck.txt; $A back_tuck /tmp/t_tuck.txt startVz=-0.67 > /dev/null
echo "== double_back_tuck"; $T $YK_DOUBLE --n $N --pass double_back_tuck,landing --skill 0 \
  --vars $CONTACT,openAngle:9:12.5,tTuck:0:0.15 \
  --targets vz=4.2:0.2,vx=3.21:0.3,tc=0.13:0.02,grf=7600:800,somer=2.0:0.05,trunk=-5:10 > /tmp/t_dbt.txt
tail -12 /tmp/t_dbt.txt; $A double_back_tuck /tmp/t_dbt.txt startVz=-0.27 > /dev/null
cmake --build build -j4 > /dev/null
echo "== whip (must be followed by a layout)"; $T --speed 4.8 --set 0.startVz=-0.4 --n $N --pass whip,back_layout,landing --skill 0 --require 1 \
  --vars kneeAbs:0:0.9,tExt:0:0.08,extTime:0.04:0.15,hipExt:-0.8:0.2,archSpine:-1.2:0,armSwing:2.5:3.6,armTime:0.06:0.2,snapAngle:2.5:5,snapHip:0:1.2,snapTime:0.06:0.2,startLean:-1.3:0,startOmega:1:14 \
  --targets flight=0.37:0.08,vz=1.8:0.4 > /tmp/t_whip.txt
tail -12 /tmp/t_whip.txt; $A whip /tmp/t_whip.txt startVz=-0.4 > /dev/null
echo "== back_handspring (must be followed by a layout)"; $T --speed 4.8 --set 0.startVz=-0.4 --n $N --pass back_handspring,back_layout,landing --skill 0 --require 1 \
  --vars kneeAbs:0:0.9,tExt:0:0.08,extTime:0.04:0.15,hipExt:-0.8:0.2,archSpine:-1.2:0,armSwing:2.5:3.6,armTime:0.06:0.2,snapHip:0:1.2,snapTime:0.06:0.2,shoulderPush:-0.6:0.6,landHip:0:1,landKnee:0:0.8,landShoulder:0.5:3,startLean:-1.3:0,startOmega:1:14 \
  --targets gap=0.15:0.06,flight=0.12:0.06 > /tmp/t_bhs.txt
tail -12 /tmp/t_bhs.txt; $A back_handspring /tmp/t_bhs.txt startVz=-0.4 > /dev/null
cmake --build build -j4 > /dev/null
echo "== round_off (must be followed by a handspring)"; $T --speed 5.0 --n $N --pass round_off,back_handspring,back_layout --skill 0 --require 1 \
  --vars entryAngle:1.6:2.9,entryOmega:1:10,entryVz:-2.5:-0.2,entrySplit:0:2,snapHip:0.0:1.2,shoulderPush:-0.6:0.6,snapTime:0.06:0.2,halfTurnTime:0.1:0.3,archHip:-0.8:0.2,archSpine:-0.8:0.2,joinTime:0.04:0.15,snapDelay:0.0:0.2,entryTwist:0.8:2.6,entryTwistRate:0:10 \
  --targets facingBack=0:10,flight=0.12:0.06,trunk=-30:8,tc=0.18:0.04 > /tmp/t_ro.txt
tail -12 /tmp/t_ro.txt; $A round_off /tmp/t_ro.txt > /dev/null
cmake --build build -j4 > /dev/null
echo "== back_handspring after round_off (transition entry)"; $T --speed 5.0 --n $N --pass round_off,back_handspring,back_layout --skill 1 --require 2 \
  --vars kneeAbs:0:0.9,tExt:0:0.08,extTime:0.04:0.15,hipExt:-0.8:0.2,archSpine:-1.2:0,armSwing:2.5:3.6,armTime:0.06:0.2,snapHip:0:1.2,snapTime:0.06:0.2,shoulderPush:-0.6:0.6,landHip:0:1,landKnee:0:0.8,landShoulder:0.5:3 \
  --targets gap=0.15:0.06,flight=0.12:0.06,tc=0.2:0.05,trunk=-30:10 > /tmp/t_ro_bhs.txt
tail -8 /tmp/t_ro_bhs.txt; $A round_off__back_handspring /tmp/t_ro_bhs.txt > /dev/null
cmake --build build -j4 > /dev/null
echo ALLDONE
