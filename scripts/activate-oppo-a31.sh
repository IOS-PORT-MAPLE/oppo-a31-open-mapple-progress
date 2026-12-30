#!/bin/bash
# Source from bash or zsh to activate the Oppo A31 Sydney product.
export XCODE15_DEVELOPER_DIR=/Applications/Xcode_15.4.app/Contents/Developer
export KDKROOT='/Users/sailendharsudhakaran/Documents/Codex/2026-12-28/new-chat/work/toolchains/KDK_13.5_22G74.kdk'
cd '/Users/sailendharsudhakaran/Documents/Codex/2026-12-28/new-chat/work/open-mapple-sydney' || return 1
. build/envsetup.sh
lunch mapple_oppo_a31-userdebug
