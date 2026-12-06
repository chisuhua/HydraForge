// src/common/mcp/mcp_stdio_transport.cpp
// 功能描述：MCP stdio transport 实现（posix_spawn + 换行分帧 + 超时 + 收尸）。
// 并发/资源纪律（AGENTS.md 模式 #6 / Wave 4.5–4.7 的教训，本文件逐条规避）：
//   - **不**起读线程：读用 poll(POLLIN, 剩余时间) 同步做 ⇒ 没有 detach、没有悬垂栈引用、
//     没有「析构不唤醒」这一类死锁面。
//   - 写用「本线程临时屏蔽 SIGPIPE」的 write 封装：本仓**没有** process-wide 的
//     signal(SIGPIPE, SIG_IGN)（Wave 4.7 已确认），而 `send(MSG_NOSIGNAL)` 在 **pipe** 上
//     不可用（Linux 返回 ENOTSOCK）⇒ 子进程被杀后普通 write 会 SIGPIPE 打死宿主。
//   - 收尸用 waitpid(WNOHANG) + 有界宽限，**绝不**无限 join（子进程卡死时 close() 也要能返回）。
// 作者：Phase 4.1 T2.1–T2.4
// 最后修改日期：2026-12-05
#include "common/mcp/mcp_stdio_transport.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>

extern char** environ;

namespace agenticdsl {
namespace mcp {
namespace {

constexpr std::int64_t kKillGraceMs = 100;
constexpr int kKillPollRounds = 5;

/// 帧错误信息里附带的**内容样本上限**（两条帧错误路径共用同一个数，别各写一份）。
/// 用途：超限既可能是「server 回了个巨大结果」也可能是「一行垃圾把帧撑爆」——
/// 只看字节数区分不了，而这两者的后续处置不同。样本只做诊断，**不改变判定语义**。
constexpr std::size_t kErrorHeadSampleBytes = 120;

bool spawn_ok(pid_t pid, int rc) { return rc == 0 && pid > 0; }

/// 关掉一个 fd 并复位（幂等，便于析构路径重复调用）。
void close_fd(int& fd) {
  if (fd >= 0) {
    ::close(fd);
    fd = -1;
  }
}

/// 向管道写一段数据，且**不会**因对端关闭而把宿主打死。
///
/// 为什么不用 `send(..., MSG_NOSIGNAL)`：本仓的通道是 **pipe**，Linux 上对非 socket fd
/// 调 send() 直接返回 `ENOTSOCK`（实测），MSG_NOSIGNAL 这条路走不通。
/// 为什么不用 `signal(SIGPIPE, SIG_IGN)`：那是**进程级**全局行为改变，
/// 会影响同进程里所有其它写端（本仓对信号处理器有前科，见 fix-tool-registry-signal-handler-shutdown）
/// ⇒ 只在本线程**临时屏蔽**，写完立刻把挂起的 SIGPIPE **吃掉**再恢复掩码
/// （不吃掉的话，恢复掩码的瞬间会被投递 ⇒ 默认动作仍然打死进程）。
ssize_t write_no_sigpipe(int fd, const void* data, std::size_t len) {
  sigset_t mask;
  sigemptyset(&mask);
  sigaddset(&mask, SIGPIPE);
  sigset_t previous;
  const bool blocked = ::pthread_sigmask(SIG_BLOCK, &mask, &previous) == 0;

  ssize_t written = 0;
  int saved_errno = 0;
  for (;;) {
    written = ::write(fd, data, len);
    if (written >= 0) break;
    if (errno == EINTR) continue;
    saved_errno = errno;
    break;
  }
  if (written < 0) errno = saved_errno;

  if (blocked) {
    sigset_t pending;
    sigemptyset(&pending);
    if (::sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE) == 1) {
      siginfo_t ignored{};
      (void)::sigwaitinfo(&mask, &ignored);  // 消费掉，别让它落到恢复后的默认动作上
    }
    ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
  }
  return written;
}

/// 读端是否已确定关闭（子进程死了但 pipe 还没完全关时，write 可能不立即 EPIPE）。
bool child_reaped(pid_t pid) {
  if (pid <= 0) return true;
  pid_t ret = ::waitpid(pid, nullptr, WNOHANG);
  return ret == pid || (ret == -1 && errno == ECHILD);
}

}  // namespace

McpStdioTransport::McpStdioTransport(McpServerConfig config) : config_(std::move(config)) {}

McpStdioTransport::~McpStdioTransport() { close(); }

bool McpStdioTransport::open(std::string& error) {
  if (child_pid_ > 0) return true;  // 已开
  if (config_.command.empty()) {
    error = "stdio server requires a non-empty command";
    return false;
  }

  int to_child[2] = {-1, -1};    // 父写 → 子 stdin
  int from_child[2] = {-1, -1};  // 子 stdout → 父读

  // ⚠️ **只能给父进程那一端设 O_NONBLOCK**。管道的两端是两个独立的 open file
  // description，但 dup2 会把「父端的 flag」带进子进程：若直接在创建时给整条管道加
  // O_NONBLOCK，子进程的 fd 0/1 也是非阻塞的 ⇒ 假 server 的 `std::getline` 撞到
  // EAGAIN 立刻判 EOF 退出（实测症状：posix_spawn 成功、第一次 write 就 Broken pipe，
  // 而 /bin/sh 会自己打印 "turning off NDELAY mode" —— 这正是该 bug 的指纹）。
  // ⇒ 先只加 O_CLOEXEC，spawn 之后单独给父端置非阻塞，超时完全由 poll 的 deadline 决定。
  if (::pipe2(to_child, O_CLOEXEC) < 0) {
    error = std::string("pipe2(stdin) failed: ") + std::strerror(errno);
    return false;
  }
  if (::pipe2(from_child, O_CLOEXEC) < 0) {
    const int saved = errno;
    close_fd(to_child[0]);
    close_fd(to_child[1]);
    error = std::string("pipe2(stdout) failed: ") + std::strerror(saved);
    return false;
  }

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);

  // 顺序敏感（同 skill_interpreter 的先例）：**先 dup2 再 closefrom**。
  // 反过来会把刚 dup 进来的 fd 一起关掉（dup2 的目标 0/1 < 3 不受 closefrom 影响，
  // 但 addclosefrom 若先执行，pipe 端点在 dup2 之前就已关闭 ⇒ 子进程拿到坏 fd）。
  posix_spawn_file_actions_adddup2(&actions, to_child[0], STDIN_FILENO);
  posix_spawn_file_actions_adddup2(&actions, from_child[1], STDOUT_FILENO);
  // stderr **不动**：子进程继承宿主 stderr ⇒ server 日志直接进宿主日志面（硬约束 4）。
  posix_spawn_file_actions_addclosefrom_np(&actions, 3);

  std::string cwd_error;
  if (!config_.cwd.empty()) {
    // 先自己判目录是否存在：glibc 会把「子进程 chdir 失败」映射成
    // `posix_spawn` 返回 **ENOENT**，于是错误文案变成 "posix_spawn(\"/bin/sh\") failed:
    // No such file or directory" —— 明明 /bin/sh 在，指向的却是可执行文件，
    // 排查方向被带偏。提前检查 ⇒ 错误点名 cwd。
    std::error_code ec;
    if (!std::filesystem::is_directory(config_.cwd, ec)) {
      cwd_error = "cannot set cwd \"" + config_.cwd + "\": not a directory";
    } else if (posix_spawn_file_actions_addchdir_np(&actions, config_.cwd.c_str()) != 0) {
      // glibc 过旧或路径非法 ⇒ 明确报错，不静默沿用宿主 cwd（server 可能依赖其工作目录）。
      cwd_error = "cannot set cwd \"" + config_.cwd + "\" for stdio server";
    }
  }
  if (!cwd_error.empty()) {
    posix_spawn_file_actions_destroy(&actions);
    close_fd(to_child[0]);
    close_fd(to_child[1]);
    close_fd(from_child[0]);
    close_fd(from_child[1]);
    error = cwd_error;
    return false;
  }

  // argv
  std::vector<std::string> arg_storage;
  std::vector<char*> argv;
  arg_storage.push_back(config_.command);
  for (const auto& arg : config_.args) arg_storage.push_back(arg);
  for (auto& slot : arg_storage) argv.push_back(slot.data());
  argv.push_back(nullptr);

  // envp = 继承宿主环境 + server 级覆盖（配置写同名键 ⇒ 覆盖，不是追加两份）
  std::vector<std::string> env_storage;
  for (char** it = ::environ; it != nullptr && *it != nullptr; ++it) env_storage.emplace_back(*it);
  for (const auto& [key, value] : config_.env) {
    const std::string prefix = key + "=";
    bool replaced = false;
    for (auto& slot : env_storage) {
      if (slot.size() >= prefix.size() && slot.compare(0, prefix.size(), prefix) == 0) {
        slot = prefix + value;
        replaced = true;
        break;
      }
    }
    if (!replaced) env_storage.push_back(prefix + value);
  }
  std::vector<char*> envp;
  for (auto& slot : env_storage) envp.push_back(slot.data());
  envp.push_back(nullptr);

  pid_t pid = -1;
  const int rc = ::posix_spawn(&pid, config_.command.c_str(), &actions, nullptr, argv.data(),
                               envp.data());
  posix_spawn_file_actions_destroy(&actions);

  if (!spawn_ok(pid, rc)) {
    close_fd(to_child[0]);
    close_fd(to_child[1]);
    close_fd(from_child[0]);
    close_fd(from_child[1]);
    error = "posix_spawn(\"" + config_.command + "\") failed: " + std::strerror(rc);
    return false;
  }

  child_pid_ = pid;
  to_child_fd_ = to_child[1];
  from_child_fd_ = from_child[0];
  close_fd(to_child[0]);    // 子进程已 dup2 到 STDIN
  close_fd(from_child[1]);  // 子进程已 dup2 到 STDOUT

  // 父端非阻塞（子端保持阻塞，理由见上面 pipe2 的注释）。失败不致命：
  // 退化成「poll 说可读写后可能仍阻塞」，但 poll 已经保证了可读/可写才动手。
  if (::fcntl(to_child_fd_, F_SETFL, ::fcntl(to_child_fd_, F_GETFL, 0) | O_NONBLOCK) < 0 ||
      ::fcntl(from_child_fd_, F_SETFL, ::fcntl(from_child_fd_, F_GETFL, 0) | O_NONBLOCK) < 0) {
    error = std::string("failed to set non-blocking on MCP stdio pipes: ") + std::strerror(errno);
    close();
    return false;
  }

  framer_.clear();
  dead_ = false;
  return true;
}

bool McpStdioTransport::send(const nlohmann::json& message, std::string& error) {
  if (dead_ || to_child_fd_ < 0) {
    error = "stdio channel is closed";
    return false;
  }
  // 硬约束 3：一行一条。dump() 是**紧凑**序列化，字符串里的换行会被转义成 \\n
  // ⇒ 结果里不含裸换行，帧边界由我们追加的这一个 '\n' 唯一决定。
  std::string payload = message.dump();
  payload.push_back('\n');

  // 整个 send 共享**一个** deadline：写在循环里，若每轮都重算 timeout_ms，
  // 一个持续半写的 server 就能把 send 拖到 N×timeout。
  const std::int64_t budget = op_timeout_ms_ > 0 ? op_timeout_ms_ : config_.timeout_ms;
  const std::int64_t write_deadline = steady_now_ms() + budget;
  std::size_t written = 0;
  while (written < payload.size()) {
    const std::int64_t left = remaining_ms(write_deadline);
    if (left <= 0) {
      dead_ = true;
      error = "stdio write timed out";
      return false;
    }
    pollfd pfd{};
    pfd.fd = to_child_fd_;
    pfd.events = POLLOUT;
    const int pr = ::poll(&pfd, 1, static_cast<int>(left));
    if (pr < 0) {
      if (errno == EINTR) continue;
      dead_ = true;
      error = std::string("poll(POLLOUT) failed: ") + std::strerror(errno);
      return false;
    }
    if (pr == 0) {
      if (child_reaped(child_pid_)) {
        child_pid_ = -1;
        dead_ = true;
        error = "stdio write failed: server process exited";
        return false;
      }
      dead_ = true;
      error = "stdio write timed out";
      return false;
    }
    // MSG_NOSIGNAL 在 pipe 上不可用（ENOTSOCK）⇒ 用带 SIGPIPE 屏蔽的 write（见 helper 注释）。
    const ssize_t n = write_no_sigpipe(to_child_fd_, payload.data() + written,
                                       payload.size() - written);
    if (n > 0) {
      written += static_cast<std::size_t>(n);
      continue;
    }
    if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
    dead_ = true;
    error = std::string("stdio write failed: ") + (n < 0 ? std::strerror(errno) : "short write");
    return false;
  }
  return true;
}

McpReceive McpStdioTransport::receive(nlohmann::json& out, std::int64_t deadline_ms,
                                     std::string& error) {
  if (dead_) {
    error = "stdio channel is closed";
    return McpReceive::kError;
  }
  if (from_child_fd_ < 0) {
    error = "stdio channel is not open";
    return McpReceive::kError;
  }

  for (;;) {
    std::string line;
    if (framer_.next_line(line)) {
      // 允许空行（部分 server 会回 \n\n；**CRLF 跨块**时也会多出一个空行）：
      // 跳过而不是当协议错误。
      if (line.empty()) continue;
      try {
        out = nlohmann::json::parse(line);
      } catch (const std::exception& e) {
        // 硬约束 4：stdout **只允许** MCP 消息。这里出现非 JSON ⇒ 帧错位（多半是
        // server 把人类日志写到了 stdout，或回了多行 JSON）⇒ **置死**通道并报可读原因。
        // 不做「跳过这行继续」：跳过会把后续每条消息都错位一格，症状是莫名超时。
        dead_ = true;
        error = std::string("non-JSON line on MCP stdout (stdout must carry MCP messages "
                            "only): ") +
                e.what() + " | head=" + line.substr(0, kErrorHeadSampleBytes);
        return McpReceive::kError;
      }
      return McpReceive::kMessage;
    }

    if (framer_.pending_bytes() > kMaxStdioLineBytes) {
      // 硬约束 15：无界缓冲会把宿主 OOM。超限 ⇒ 断开，不等它继续涨。
      // ⚠️ 判定语义**不变**（置死、不跳过）；只补一段内容样本用于归因 —— 超限可能
      //   是「server 回了个巨大结果」也可能是「一行垃圾把帧撑爆」，后续处置不同。
      dead_ = true;
      error = "MCP stdout line exceeds " + std::to_string(kMaxStdioLineBytes) +
              " bytes; aborting channel instead of buffering further | head=" +
              framer_.head_sample(kErrorHeadSampleBytes);
      return McpReceive::kError;
    }

    const std::int64_t left = remaining_ms(deadline_ms);
    if (left <= 0) {
      // 到期前先收一次尸：子进程已退出却报「超时」会让调用方白等到 deadline。
      if (child_reaped(child_pid_)) {
        child_pid_ = -1;
        dead_ = true;
        error = "server process exited";
        return McpReceive::kClosed;
      }
      return McpReceive::kTimeout;
    }

    // 小切片等待：pr==0 只表示「这个切片没动静」，**不是**整体超时 ——
    // 直接返回会让 deadline 还没到就误报超时；也顺带给了收尸检查的节奏。
    const int slice_ms = static_cast<int>(left < 200 ? left : 200);
    pollfd pfd{};
    pfd.fd = from_child_fd_;
    pfd.events = POLLIN;
    const int pr = ::poll(&pfd, 1, slice_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      dead_ = true;
      error = std::string("poll(POLLIN) failed: ") + std::strerror(errno);
      return McpReceive::kError;
    }
    if (pr == 0) {
      if (child_reaped(child_pid_)) {
        // 子进程已退出：管道里若还有半条消息，下一轮循环会把它当 mid-message 判错。
        child_pid_ = -1;
        dead_ = true;
        error = "server process exited";
        return framer_.pending_bytes() == 0 ? McpReceive::kClosed : McpReceive::kError;
      }
      continue;
    }

    char chunk[4096];
    const ssize_t n = ::read(from_child_fd_, chunk, sizeof(chunk));
    if (n > 0) {
      framer_.append(chunk, static_cast<std::size_t>(n));
      continue;
    }
    if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
    if (n == 0) {
      // EOF：管道里若还留着没有行终止符的尾巴，那是一条不完整消息 ⇒ 判帧错误。
      if (framer_.pending_bytes() > 0) {
        dead_ = true;
        error = "server closed stdout mid-message (" + std::to_string(framer_.pending_bytes()) +
                " bytes without a terminating newline)";
        framer_.clear();
        return McpReceive::kError;
      }
      dead_ = true;
      return McpReceive::kClosed;
    }
    dead_ = true;
    error = std::string("stdio read failed: ") + std::strerror(errno);
    return McpReceive::kError;
  }
}

void McpStdioTransport::reap_child() {
  if (child_pid_ <= 0) return;
  const pid_t pid = child_pid_;

  // 先 SIGTERM 给一个干净的退出机会，再有界轮询，最后 SIGKILL + 回收。
  ::kill(pid, SIGTERM);
  for (int round = 0; round < kKillPollRounds; ++round) {
    pid_t ret = ::waitpid(pid, nullptr, WNOHANG);
    if (ret == pid) {
      child_pid_ = -1;
      return;
    }
    if (ret == -1 && errno == ECHILD) {
      child_pid_ = -1;
      return;
    }
    ::usleep(static_cast<useconds_t>(kKillGraceMs) * 1000);
  }
  // 仍活着 ⇒ SIGKILL 后**阻塞**回收一次。这里 join 是有界的：SIGKILL 不可被捕获，
  // 唯一能长时间挡住的是不可中断睡眠（D 态），那种情况下进程本来也杀不掉。
  ::kill(pid, SIGKILL);
  int status = 0;
  pid_t ret = ::waitpid(pid, &status, 0);
  if (ret == pid || (ret == -1 && errno == ECHILD)) child_pid_ = -1;
}

void McpStdioTransport::close() {
  close_fd(to_child_fd_);
  reap_child();
  close_fd(from_child_fd_);
  framer_.clear();
  dead_ = false;
}

}  // namespace mcp
}  // namespace agenticdsl
