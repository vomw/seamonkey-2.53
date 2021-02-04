rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p packed_simd
cargo update -p cfg-if --precise 0.1.10 -Z minimal-versions

cd ../gtest/rust
cargo update -p packed_simd
cargo update -p cfg-if --precise 0.1.10 -Z minimal-versions
