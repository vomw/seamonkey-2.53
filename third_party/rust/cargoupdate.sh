rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p bindgen --precise 0.29.1 -Z minimal-versions

cd ../gtest/rust
cargo update -p bindgen --precise 0.29.1 -Z minimal-versions

cd ../../rust
cargo update -p bindgen --precise 0.31.3 -Z minimal-versions

cd ../gtest/rust
cargo update -p bindgen --precise 0.31.3 -Z minimal-versions
