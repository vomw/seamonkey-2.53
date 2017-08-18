rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p gleam --precise 0.4.8 -Z minimal-versions

cd ../gtest/rust
cargo update -p gleam --precise 0.4.8 -Z minimal-versions
