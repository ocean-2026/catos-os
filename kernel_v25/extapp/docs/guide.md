# 入门指南

## 第一步：打开文档

1. 在桌面打开 **浏览器**
2. 地址栏输入 `/docs/guide.md` 回车
3. 也可以双击文件管理器中的 `.md` 条目

## 第二步：阅读代码

下面是一段示例代码，展示如何调用系统接口：

```
catos_api_t *__ce_api = 0;

int ce_main(int argc, char **argv) {
    __ce_api->console_write("Hello, CatOS");
    return 0;
}
```

## 第三步：样式对照

- 无序列表第一项：**粗体** 与 `code` 混排
- 无序列表第二项：*斜体* 强调
- 回到 [欢迎页](welcome.md)

### 小结

有序列表用于步骤，无序列表用于要点，代码块保留换行与缩进。
