//! 子集验证脚手架：url_rs/percent.rs（percent 编码/解码）。
#![no_std]
extern crate alloc;
mod percent;
pub use percent::{decode, encode, EncodeSet, encode_byte_into};
