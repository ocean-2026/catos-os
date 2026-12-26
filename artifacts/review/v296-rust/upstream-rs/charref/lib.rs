//! 子集验证脚手架（移植自 nordstjernen-sol-browser html5_rs/entities.rs + charref.rs）。
//! 上游 crate 根为 html5_rs；这里只取实体表 + 命名字符引用解析器，验证能否在
//! CatOS no_std + core+alloc 环境下编成 i686 对象。上游源码未改动，仅做模块包装。
#![no_std]

extern crate alloc;

mod entities;
mod charref;

pub use charref::{consume, incomplete, lookup};
