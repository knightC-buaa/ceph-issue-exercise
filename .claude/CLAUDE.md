# 项目规则

## 1. 文件引用路径规则

1. 回复中的文件引用：使用绝对路径，行号锚点示例：`[SnapRealm.cc:150](/home/archer/code/openSource/ceph/src/mds/SnapRealm.cc#L150)`。
2. Markdown 文档中的链接：使用相对于当前文档的相对路径，例如 `[fs_types.cc:45](../../../../openSource/ceph/src/common/fs_types.cc#L45)`。
   - 原因：VS Code 把以 `/` 开头的 Markdown 链接按工作区根目录解析，绝对路径会被拼成 `/home/archer/code/idea/ai-store/home/archer/...` 而打不开。
3. Markdown 文档中仅作说明的纯文本路径（如工作目录）：可使用绝对路径。
4. 提交说明（commit message / PR 描述）中引用仓库文件：使用相对仓库根目录的路径，不写本机绝对路径。

## 2. Python 环境与依赖管理统一使用 uv

1. 所有 Python 虚拟环境统一用 `uv venv` 创建，禁止使用原生 `python -m venv`、`virtualenv` 等方式。
2. 所有 Python 包操作统一使用 `uv pip`；项目有 `pyproject.toml` 时使用 `uv add` / `uv sync`。禁止直接执行 `pip` / `pip3`。
3. 运行 Python 脚本和测试优先使用 `uv run ...`，或使用由 `uv venv` 创建的 `.venv`。
4. 需要指定 Python 版本时使用 `uv python install <version>` 与 `uv venv --python <version>`，不依赖系统 Python 版本。
5. 原因：统一工具链，避免 pip、venv 等工具混用造成环境不一致；uv 兼容 pip 接口且创建环境、安装依赖更快。
