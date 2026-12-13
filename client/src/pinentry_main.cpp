// noctalia-pinentry: gpg-agent's pinentry-program. Speaks the pinentry Assuan protocol with the
// agent on stdin/stdout and shows each GETPIN/CONFIRM/MESSAGE in the lbssousa/secret-prompts
// Noctalia plugin. Key passphrases can be saved in, and then come from, the user's keyring.
// Without a reachable shell or plugin (TTY, SSH session, Noctalia not running)
// it execs $NOCTALIA_PINENTRY_FALLBACK with the same arguments, e.g. pinentry-curses.

#include "assuan_session.h"
#include "keyring.h"
#include "process.h"
#include "prompt_bridge.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

namespace {

  [[noreturn]] void fallback(char** argv) {
    const char* program = std::getenv("NOCTALIA_PINENTRY_FALLBACK");
    if (program != nullptr && program[0] != '\0') {
      argv[0] = const_cast<char*>(program);
      ::execv(program, argv);
      std::fprintf(stderr, "noctalia-pinentry: cannot run %s: %s\n", program, std::strerror(errno));
    } else {
      std::fprintf(stderr, "noctalia-pinentry: Noctalia is not reachable and no fallback is set\n");
    }
    std::_Exit(1);
  }

} // namespace

int main(int /*argc*/, char** argv) {
  using secret_prompt::AssuanSession;
  using secret_prompt::BridgeStatus;

  std::signal(SIGPIPE, SIG_IGN);
  if (!secret_prompt::pluginReachable()) {
    fallback(argv);
  }

  secret_prompt::forbidCoreDumps();
  auto keyring = secret_prompt::Keyring::fromEnv();
  AssuanSession session(secret_prompt::PromptOrigin::Gpg);
  if (!secret_prompt::writeAll(STDOUT_FILENO, AssuanSession::greeting())) {
    return 1;
  }

  std::string buffer;
  std::string out;
  char chunk[1024];
  while (true) {
    const auto newline = buffer.find('\n');
    if (newline == std::string::npos) {
      if (buffer.size() > secret_prompt::kAssuanLineMax) {
        return 1;
      }
      const auto n = ::read(STDIN_FILENO, chunk, sizeof(chunk));
      if (n < 0 && errno == EINTR) {
        continue;
      }
      if (n <= 0) {
        return 0;
      }
      buffer.append(chunk, static_cast<std::size_t>(n));
      continue;
    }
    const std::string line = buffer.substr(0, newline);
    buffer.erase(0, newline + 1);

    out.clear();
    const auto action = session.feedLine(line, out);
    std::string secret;
    if (action == AssuanSession::Action::Prompt
        && keyring.enabled()
        && session.startLookup()
        && keyring.lookup(secret_prompt::gpgKeyringItem(session.keyringKey()), secret)) {
      session.answerFromKeyring(secret, out);
    } else if (action == AssuanSession::Action::Prompt) {
      auto request = session.request();
      request.offerSave =
          request.kind == secret_prompt::PromptKind::Pin && keyring.enabled() && !session.keyringKey().empty();
      auto answer = secret_prompt::askPlugin(request, STDIN_FILENO);
      switch (answer.status) {
      case BridgeStatus::Ok:
        if (session.request().kind == secret_prompt::PromptKind::Pin) {
          session.answerPin(answer.value, out, answer.save);
        } else {
          session.answerConfirm(true, out);
        }
        break;
      case BridgeStatus::NotOk:
        session.answerConfirm(false, out);
        break;
      case BridgeStatus::TimedOut:
        session.answerTimeout(out);
        break;
      case BridgeStatus::Aborted:
        secret_prompt::wipe(answer.value);
        return 1;
      case BridgeStatus::Unreachable:
      case BridgeStatus::Cancelled:
        session.answerCancel(out);
        break;
      }
      secret_prompt::wipe(answer.value);
    } else if (action == AssuanSession::Action::Forget) {
      session.answerForget(keyring.clear(secret_prompt::gpgKeyringItem(session.forgetKey())), out);
    } else if (std::string key; action == AssuanSession::Action::Close && session.takePendingSave(key, secret)) {
      // Before answering BYE: the agent may kill us right after it.
      keyring.store(secret_prompt::gpgKeyringItem(key), secret);
      secret_prompt::wipe(secret);
    }
    const bool written = secret_prompt::writeAll(STDOUT_FILENO, out);
    secret_prompt::wipe(out);
    if (!written) {
      return 1;
    }
    if (action == AssuanSession::Action::Close) {
      return 0;
    }
  }
}
