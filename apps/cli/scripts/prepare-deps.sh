#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."

# MiniRTC is vendored in this repository, so native builds never fetch a
# submodule. Keep this check as a fast, explicit failure instead of letting a
# partially copied tree surface as a compiler error.
test -f deps/submodules/minirtc/xmake.lua
test -d deps/submodules/minirtc/src
