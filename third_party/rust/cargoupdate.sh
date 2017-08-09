rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p freetype --precise 0.3.0 -Z minimal-versions
cargo update -p fxhash --precise 0.2.1 -Z minimal-versions

cd ../gtest/rust
cargo update -p freetype --precise 0.3.0 -Z minimal-versions
cargo update -p fxhash --precise 0.2.1 -Z minimal-versions
