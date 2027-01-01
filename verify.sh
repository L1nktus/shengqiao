#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
./build/mixer-test
xcrun clang -O2 -Wall -Wextra -Werror resampler_test.c -o ./build/resampler-test
./build/resampler-test
xcrun clang -O2 -Wall -Wextra -Werror -DMIXER_NO_AUDIO mixer.c quality_test.c -o ./build/quality-test
./build/quality-test
xcrun clang -O2 -Wall -Wextra -Werror -DMIXER_NO_AUDIO mixer.c pacing_test.c -o ./build/pacing-test
./build/pacing-test
xcrun clang -O2 -Wall -Wextra -Werror -DMIXER_NO_AUDIO mixer.c bluetooth_burst_test.c -o ./build/bluetooth-burst-test
./build/bluetooth-burst-test
./build/receiver-policy-test
./build/receiver-control-test
python3 pairing_test.py ./build
python3 supervisor_test.py ./build/session-supervisor
xcrun swiftc -swift-version 5 -parse-as-library ReceivingControl.swift ReceivingControlTests.swift -o ./build/receiving-control-test
./build/receiving-control-test
xcrun swiftc -swift-version 5 -parse-as-library ReceivingControl.swift LocalControlServer.swift ControlTestHost.swift -o ./build/control-test-host
xcrun clang -fobjc-arc -Wall -Wextra -Werror -Wno-unused-function -DBTMIX_TEST_SOCKET=1 btmixctl.m -framework Foundation -o ./build/btmixctl-test
python3 control_ipc_test.py ./build/control-test-host ./build/btmixctl-test
xcrun clang -O2 -Wall -Wextra -Werror -DMIXER_NO_AUDIO mixer.c mixer_stress.c -o ./build/mixer-stress
./build/mixer-stress
codesign --verify --deep --strict build/声桥.app
python3 menu_session_test.py
xcrun clang -O2 -Wall -Wextra -Werror -Ivendor/portaudio/include mixer.c output_test.c -o ./build/output-test
for scenario in normal open start both; do
    ./build/output-test "$scenario"
done
bash timing_test.sh

python3 lan_test.py
xcrun clang -O2 lan_latency_test.c -framework CoreAudio -framework CoreFoundation -framework AudioUnit -framework AudioToolbox -o ./build/lan-latency-test
./build/lan-latency-test
xcrun clang -O2 lan_burst_test.c -framework CoreAudio -framework CoreFoundation -framework AudioUnit -framework AudioToolbox -o ./build/lan-burst-test
./build/lan-burst-test
xcrun clang -O2 lan_prediction_test.c -framework CoreAudio -framework CoreFoundation -framework AudioUnit -framework AudioToolbox -o ./build/lan-prediction-test
./build/lan-prediction-test
xcrun clang -O2 lan_onset_test.c -framework CoreAudio -framework CoreFoundation -framework AudioUnit -framework AudioToolbox -o ./build/lan-onset-test
./build/lan-onset-test
