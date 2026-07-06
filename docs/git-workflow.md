# Git Workflow

## 分支建议

- `main`: 稳定版本。
- `dev`: 日常集成分支。
- `feature/<name>`: 单个功能或文档任务。
- `fix/<name>`: 缺陷修复。

## 提交建议

一次提交只做一类事情。

提交信息示例：

```text
docs: add requirements for ai coding agent
build: add local build script
feat: add shell tool interface
test: add context storage tests
```

## 提交前检查

```bash
./scripts/build.sh
./scripts/test.sh
./scripts/lint.sh
```

## 不应提交

- `build/`
- `.DS_Store`
- 本地日志文件
- 密钥和 token
- 本地运行数据

## 推荐流程

1. 从 `dev` 创建功能分支。
2. 完成一个小功能或一组文档修改。
3. 运行本地检查。
4. 提交代码。
5. 合并回 `dev`。
6. 稳定后再合并到 `main`。
