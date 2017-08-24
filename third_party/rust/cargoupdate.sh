rustup default nightly-pc-windows-msvc

cd ../../toolkit/library/rust
cargo update -p darling:0.2.0 --precise 0.2.0 -Z minimal-versions
cargo update -p lazy_static:0.2.8 --precise 0.2.8 -Z minimal-versions
cargo update -p ident_case:1.0.0 --precise 1.0.0 -Z minimal-versions

cd ../gtest/rust
cargo update -p darling:0.2.0 --precise 0.2.0 -Z minimal-versions
cargo update -p lazy_static:0.2.8 --precise 0.2.8 -Z minimal-versions
cargo update -p ident_case:1.0.0 --precise 1.0.0 -Z minimal-versions
