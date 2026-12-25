#!/bin/bash
# try_deb.sh FOLDER: installs the .deb of FOLDER, starts it on a virtual screen and fails
# when it does not install, ends by itself or does not load its interface.
# Only for a container or a test machine: it installs packages and makes a user.
set -e
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq "$1"/*.deb xvfb openbox xdotool libgl1-mesa-dri >/tmp/apt.log 2>&1 || {
    tail -30 /tmp/apt.log
    exit 1
}
useradd -m tryer
cat >/tmp/try.sh <<'END'
export HOME=/home/tryer XDG_RUNTIME_DIR=/tmp/run-tryer DISPLAY=:9 LIBGL_ALWAYS_SOFTWARE=1
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
cd
# there is no sound card
printf 'pcm.!default { type null }\nctl.!default { type null }\n' >.asoundrc
Xvfb :9 -screen 0 1600x900x24 >/dev/null 2>&1 &
sleep 2
openbox >/dev/null 2>&1 &
sleep 1
uborosdj >/tmp/run.log 2>&1 &
app=$!
# the first start asks for the music folder
for _ in $(seq 30); do
    xdotool search --name "Choose music" windowactivate --sync key Return >/dev/null 2>&1 && break
    sleep 2
done
sleep 45
kill -0 $app 2>/dev/null
END
alive=0
su tryer -c 'bash /tmp/try.sh' || alive=$?
grep -vi 'alsa\|jack' /tmp/run.log | tail -40
if [ $alive != 0 ]; then
    echo "FAILED: the app ended by itself"
    exit 1
fi
if grep -q 'Failed to load QML file' /tmp/run.log; then
    echo "FAILED: the interface did not load"
    exit 1
fi
echo "OK: the app runs and its interface is loaded"
