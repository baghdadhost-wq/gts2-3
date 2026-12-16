# TEST signing key — not for real watches

`update_test_key.pem` is a **public, throw-away** Ed25519 key used only by the
emulator tests and CI. Anyone can sign images with it, so a loader built with
`update_test_key.pub` accepts images from anyone.

For a watch, make your own key and keep the private part out of git:

    python3 tools/gts2_image.py keygen ~/gts2-keys
    make -C firmware/boot UPDATE_PUBKEY=~/gts2-keys/update_key.pub
    make -C firmware/os image UPDATE_KEY=~/gts2-keys/update_key.pem UPDATE_PUBKEY=~/gts2-keys/update_key.pub

See docs/UPDATE.md.
