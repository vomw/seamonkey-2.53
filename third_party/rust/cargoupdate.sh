rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p core-graphics --precise 0.9.1 -Z minimal-versions
cargo update -p core-text --precise 7.0.0 -Z minimal-versions
cargo update -p core-foundation --precise 0.4.4 -Z minimal-versions

cd ../gtest/rust
cargo update -p core-graphics --precise 0.9.1 -Z minimal-versions
cargo update -p core-text --precise 7.0.0 -Z minimal-versions
cargo update -p core-foundation --precise 0.4.4 -Z minimal-versions
