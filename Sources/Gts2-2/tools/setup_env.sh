#!/bin/sh
# Recreate the GTS 2 development environment on Ubuntu 24.04
# (native, WSL2 or a cloud container). Versions match TOOLCHAIN.lock.
#
#   sudo sh tools/setup_env.sh          # install
#   sh tools/setup_env.sh --check       # only report what is missing
#
# Needs network access to github.com, the Ubuntu archive and PyPI.
set -eu

RENODE_VERSION=1.16.1
RENODE_SHA256=00e113cdbd0f5354cf2f64bbe3f5a070d8958409542fca66e45ac97d982938c0
RENODE_URL="https://github.com/renode/renode/releases/download/v${RENODE_VERSION}/renode-${RENODE_VERSION}.linux-portable-dotnet.tar.gz"
RENODE_DIR=${RENODE_DIR:-/opt/renode}

check() {
    ok=0
    for t in arm-none-eabi-gcc python3 git make clang wasm-ld; do
        if command -v "$t" >/dev/null 2>&1; then echo "ok      $t"; else echo "MISSING $t"; ok=1; fi
    done
    if [ -x "$RENODE_DIR/renode-test" ]; then
        echo "ok      renode ($("$RENODE_DIR/renode" --version 2>/dev/null | head -1))"
    else
        echo "MISSING renode in $RENODE_DIR"; ok=1
    fi
    if python3 -c "import cryptography" 2>/dev/null; then
        echo "ok      python cryptography (image signing)"
    else
        echo "MISSING python cryptography"; ok=1
    fi
    if python3 -c "import robot" 2>/dev/null; then
        echo "ok      robotframework $(python3 -c 'import robot;print(robot.__version__)')"
    else
        echo "MISSING robotframework"; ok=1
    fi
    return $ok
}

if [ "${1:-}" = "--check" ]; then
    check
    exit $?
fi

echo "== apt packages"
apt-get update -qq
DEBIAN_FRONTEND=noninteractive apt-get install -y -qq \
    gcc-arm-none-eabi libnewlib-arm-none-eabi make git python3 python3-pip curl clang lld

echo "== Renode $RENODE_VERSION"
if [ ! -x "$RENODE_DIR/renode-test" ]; then
    tmp=$(mktemp -d)
    curl -fsSL -o "$tmp/renode.tar.gz" "$RENODE_URL"
    echo "$RENODE_SHA256  $tmp/renode.tar.gz" | sha256sum -c -
    mkdir -p "$RENODE_DIR"
    tar -xzf "$tmp/renode.tar.gz" -C "$RENODE_DIR" --strip-components=1
    rm -rf "$tmp"
fi

echo "== Python test dependencies (Renode's own list) and tools"
pip install --break-system-packages -q -r "$RENODE_DIR/tests/requirements.txt"
pip install --break-system-packages -q cryptography fonttools
echo "   (font regeneration only: npm install -g lv_font_conv@1.5.3)"

echo "== Check"
check
echo
echo "Then:"
echo "  git submodule update --init --depth 1"
echo "  make -C firmware/example && $RENODE_DIR/renode-test tests/gts2_hardware.robot"
echo "  make -C firmware/os/tests/host test"
echo "  make -C firmware/os && make -C firmware/os/sdk && $RENODE_DIR/renode-test tests/gts2_os.robot"
echo "  make -C firmware/boot && make -C firmware/os test-images && $RENODE_DIR/renode-test tests/gts2_update.robot"
echo "  python3 tools/prepare_stock.py && $RENODE_DIR/renode-test tests/stock_firmware.robot"
