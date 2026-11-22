# Piece Tree 文件缓冲区 / Piece Tree file buffer

`QFileBuffer` 直接管理字节级持久化 AVL Piece Tree。原始输入保持按需读取，编辑通过分裂、拼接和路径复制发布新树根；不移动原文件数据，也不调整所有后续片段的绝对位置。

`QFileBuffer` directly manages a persistent byte-oriented AVL Piece Tree. Original input is read on demand. Edits publish a new root through splitting, joining and path copying, without moving original bytes or updating every subsequent piece offset.

## 内存与设置 / Memory and settings

编辑器设置中的 **Edit data memory per document** 控制新增载荷的内存预算：默认 16 MiB，最小 1 MiB，最大 1024 MiB。超出的载荷写入受管理的追加临时文件。设置键为 `editor.payloadMemoryMiB`，仅在新建或重新打开文档时读取；克隆视图共享同一个文档和预算。

**Edit data memory per document** controls resident added payload: 16 MiB by default, from 1 to 1024 MiB. Excess payload spills into managed append files. The setting key is `editor.payloadMemoryMiB`; it is read when creating or reopening a document. Cloned views share the document and its budget.

文件页通过 `QCache` 缓存，另有固定 16 MiB 上限。载荷预算不包括调用方的输入、原始内存设备、树节点、撤销元数据或分配器开销。缓存只保存可以重新读取的文件页，不能丢弃未落盘的编辑载荷。最后一个片段、会话或撤销引用释放后，临时源文件自动删除；仍被引用的存储段内可能保留不可达的追加范围。

A separate `QCache` has a fixed 16 MiB page budget. Payload accounting excludes caller input, original memory devices, tree nodes, undo metadata and allocator overhead. Only reloadable pages are evictable. Temporary sources are removed after their last fragment, session or undo reference is released; a retained append segment can contain unreachable ranges.

## 线程与快照 / Threads and snapshots

同步读取可以并发执行；文档内容的修改及撤销栈操作必须在文档所属线程执行。`prepare()` 可以在后台准备流式载荷，`prepareAsync()` 准备字节数组；随后使用 `QHexDocument::commitEdit()` 或 `editAsync()`。提交检查内容版本、范围和权限，版本冲突不自动重定位偏移。

Synchronous reads may run concurrently. Content mutation and undo operations belong to the document thread. `prepare()` supports worker-owned input streams; `prepareAsync()` prepares byte arrays. Submit through `QHexDocument::commitEdit()` or `editAsync()`. Commit checks revision, ranges and permissions; conflicts never automatically relocate offsets.

`readSession()` 保留不可变树根。每个消费线程调用 `createDevice()`，不要共享返回设备的 seek 游标。预算不足返回 `BudgetExceeded`；关闭或原地保存取消旧会话。

`readSession()` retains an immutable root. Each consuming thread calls `createDevice()` and owns that device's seek cursor. Insufficient budget returns `BudgetExceeded`; closing or saving in place cancels old sessions.

`QIODevice *` 输入继续支持 `IWingDevice::onOpenFile()` 返回的 `WingIODevice`。插件设备默认要求所属线程访问；`readSession(budget, true)` 允许后台读取设备通过有界、可取消的请求访问其所属线程。事件循环必须持续运行，不能在所属线程阻塞等待这样的查询。插件输入保持动态源语义，不缓存原始设备页，也不保证外部共享内存等资源的内容快照。插件所有权及关闭协议不变。

`QIODevice *` input still accepts `WingIODevice` returned by `IWingDevice::onOpenFile()`. Plugin I/O stays on the device thread. `readSession(budget, true)` enables bounded, cancellable owner-thread requests. Its event loop must remain active; do not block that thread waiting for these queries. Plugin sources remain live, without source-page caching or a guarantee of immutable external resources. Plugin ownership and closing contracts are unchanged.

## 撤销与保存 / Undo and saving

撤销命令保留树片段，避免为大范围删除或覆盖复制整段旧内容。原地保存或另存为切换文件时会流式保留旧源到临时文件，因此需要额外磁盘空间。成功后以新文件重建当前基线，保留原文档的预算和撤销历史。

Undo commands retain tree fragments rather than copying large deleted or overwritten ranges. When replacing or switching away from a file source, saving streams the old source into temporary storage, requiring additional disk space. Success rebases current content onto the saved file while the same document budget and undo history remain in effect.

`saveTo()` 保留同步接口；普通文件的后台保存使用 `saveFileAsync()`，或分开调用 `prepareSave()` 和 `commitSave()`。后台生成 `QSaveFile`，所属线程校验版本和源状态后提交。取消、版本冲突及源变化不会替换原文件。关闭后的延迟提交也会被拒绝。普通文件禁用直接覆盖回退。

`saveTo()` remains synchronous. For background file saving use `saveFileAsync()`, or split `prepareSave()` and `commitSave()`. A worker generates the `QSaveFile`; its owner validates revision and source state before committing. Cancellation, conflicts, source changes and delayed commits after closing cannot replace the original. Direct-write fallback is disabled.

插件设备通过原有 seek/write 能力写回，不套用文件重命名和截断流程。失败可能已部分写入设备，不能提供设备自身没有的事务保证。普通文件的大小和修改时间检测也不能为任意外部原地写入提供原子快照保证。

Plugin save-back uses existing seek/write capabilities, without file renaming or truncation. Failure can leave partial writes; the buffer cannot add transactions to an arbitrary device. File size and modification-time checks likewise cannot guarantee atomic snapshots against arbitrary external in-place writes.
