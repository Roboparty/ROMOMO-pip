---
name: Pull Request
about: Submit a code or documentation change / 提交代码或文档变更
---

<!-- Check the PR type / 请勾选类型 -->
- [ ] Bug fix / 问题修复
- [ ] New feature / 新功能
- [ ] Documentation / 文档
- [ ] Build / packaging / 构建或打包
- [ ] CI / workflow

## Description / 变更说明

<!-- Briefly describe what this PR changes / 简述改了什么 -->

## Scope / 影响范围

- [ ] Linux
- [ ] Windows
- [ ] Python bindings (`romomo`)
- [ ] Patches (`patches/*.patch`)
- [ ] Packaging / CI

## Testing / 测试

- [ ] `python scripts/prepare.py` succeeds
- [ ] Wheel builds successfully (`python -m build --wheel`)
- [ ] `import romomo` smoke test passes
- [ ] Tested on: [Linux x86_64 / Windows x64]
- [ ] Python version tested: [3.10 / 3.11 / 3.12]
- [ ] Hardware / adapter tested (if applicable): [ ]

## Checklist / 检查项

- [ ] No changes made directly to the read-only `roboparty_motors` submodule
- [ ] Patch series updated with standard `git format-patch` format and `Signed-off-by` if needed
- [ ] Documentation / README updated if behavior changes
- [ ] Version/changelog updated if needed
