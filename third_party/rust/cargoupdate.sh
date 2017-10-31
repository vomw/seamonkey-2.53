rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p url --precise 1.6.0 -Z minimal-versions

cd ../gtest/rust
cargo update -p url --precise 1.6.0 -Z minimal-versions
