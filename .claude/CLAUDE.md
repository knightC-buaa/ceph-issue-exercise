# 项目规则

## 1. 文件引用使用绝对路径

1. 本项目下的所有文件引用一律使用绝对路径，不使用相对路径。
2. 适用场景包括：回复中的代码引用、Markdown 文档中的链接、提交说明与笔记中的路径。
3. 行号锚点写法示例：`[SnapRealm.cc:150](/home/archer/code/openSource/ceph/src/mds/SnapRealm.cc#L150)`。
4. 原因：当前工作区只打开了 `ai-store`，相对路径或超出工作区的相对路径在编辑器中可能无法点击跳转，绝对路径可以稳定打开目标文件。

## 2. Python 环境与依赖管理统一使用 uv

1. 所有 Python 虚拟环境统一用 `uv venv` 创建，禁止使用原生 `python -m venv`、`virtualenv` 等方式。
2. 所有 Python 包操作统一使用 `uv pip`；项目有 `pyproject.toml` 时使用 `uv add` / `uv sync`。禁止直接执行 `pip` / `pip3`。
3. 运行 Python 脚本和测试优先使用 `uv run ...`，或使用由 `uv venv` 创建的 `.venv`。
4. 需要指定 Python 版本时使用 `uv python install <version>` 与 `uv venv --python <version>`，不依赖系统 Python 版本。
5. 原因：统一工具链，避免 pip、venv 等工具混用造成环境不一致；uv 兼容 pip 接口且创建环境、安装依赖更快。
