rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p bitflags:0.9.1 --precise 0.9.1 -Z minimal-versions

cd ../gtest/rust
cargo update -p bitflags:0.9.1 --precise 0.9.1 -Z minimal-versions
