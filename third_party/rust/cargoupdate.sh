rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p which --precise 1.0.3 -Z minimal-versions

cd ../gtest/rust
cargo update -p which --precise 1.0.3 -Z minimal-versions
