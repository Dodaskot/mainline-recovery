#!/bin/sh
# SPDX-License-Identifier: MIT
# Stage the consumer workflow on the checked-out package channel.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
dest=${1:?usage: stage.sh CHANNEL_CHECKOUT}
install -Dm644 "$here/verify.yml" "$dest/.github/workflows/verify-package-channel.yml"
install -Dm644 "$here/consume.sh" "$dest/.ci/consume.sh"
install -Dm644 "$here/previous.py" "$dest/.ci/previous.py"
install -Dm644 "$here/../targets.json" "$dest/.ci/targets.json"
install -Dm644 "$here/../../../keys/archlinuxarm.asc" "$dest/.ci/archlinuxarm.asc"
