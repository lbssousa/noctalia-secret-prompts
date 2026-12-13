// noctalia-askpass: SSH_ASKPASS for ssh, ssh-add and git. The prompt comes in argv[1] and
// SSH_ASKPASS_PROMPT selects the kind ("confirm", "none" or a secret). The prompt is shown in the
// lbssousa/secret-prompts Noctalia plugin; answers are printed on stdout and cancelling exits
// with status 1. The passphrase of a key file can be saved in, and then comes from, the user's
// keyring. Without a reachable shell it runs $NOCTALIA_ASKPASS_FALLBACK, or fails.

#include "askpass_plan.h"
#include "assuan_session.h"
#include "keyring.h"
#include "process.h"
#include "prompt_bridge.h"
#include "ssh_key.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <unistd.h>

namespace {

  bool printSecret(const std::string& secret) {
    return secret_prompt::writeAll(STDOUT_FILENO, secret) && secret_prompt::writeAll(STDOUT_FILENO, "\n");
  }

  // Run by ssh-keygen while unlocksKey() tries a passphrase.
  int relay() {
    std::string secret;
    const bool ok = secret_prompt::readSecret(STDIN_FILENO, secret, secret_prompt::kSavedSecretMax)
        && secret_prompt::writeAll(STDOUT_FILENO, secret);
    secret_prompt::wipe(secret);
    return ok ? 0 : 1;
  }

} // namespace

int main(int argc, char** argv) {
  using secret_prompt::AskpassMode;
  using secret_prompt::AssuanSession;
  using secret_prompt::BridgeStatus;

  std::signal(SIGPIPE, SIG_IGN);
  secret_prompt::forbidCoreDumps();
  if (std::getenv(secret_prompt::kAskpassRelayVar) != nullptr) {
    return relay();
  }
  const std::string prompt = argc > 1 ? argv[1] : "";
  const secret_prompt::AskpassPlan plan = secret_prompt::planAskpass(prompt, std::getenv("SSH_ASKPASS_PROMPT"));

  // ssh repeats the same prompt after a wrong passphrase, so a wrong one from the keyring would
  // be tried until it gave up, without a panel. Hence a passphrase is only saved, and only used,
  // after it unlocks the key.
  auto keyring = secret_prompt::Keyring::fromEnv();
  std::optional<secret_prompt::SshKey> key;
  if (keyring.enabled() && plan.mode == AskpassMode::Secret && !secret_prompt::askpassWantsVisibleInput(prompt)) {
    key = secret_prompt::keyFromPrompt(prompt);
  }
  if (std::string saved; key && !key->retry && keyring.lookup(secret_prompt::sshKeyringItem(key->path), saved)) {
    const bool good = secret_prompt::unlocksKey(*key, saved);
    const bool printed = good && printSecret(saved);
    secret_prompt::wipe(saved);
    if (good) {
      return printed ? 0 : 1;
    }
    std::fprintf(stderr, "noctalia-askpass: the saved passphrase doesn't unlock this key\n");
  }

  if (!secret_prompt::pluginReachable()) {
    if (const char* program = std::getenv("NOCTALIA_ASKPASS_FALLBACK"); program != nullptr && program[0] != '\0') {
      argv[0] = const_cast<char*>(program);
      ::execv(program, argv);
      std::fprintf(stderr, "noctalia-askpass: cannot run %s: %s\n", program, std::strerror(errno));
      return 1;
    }
    std::fprintf(stderr, "noctalia-askpass: Noctalia is not reachable\n");
    return 1;
  }

  // The same Assuan commands a pinentry client would send, run through a local session so the
  // plugin gets one request shape for both clients.
  AssuanSession session(secret_prompt::PromptOrigin::Ssh);
  std::string out;
  for (const auto& command : plan.commands) {
    if (session.feedLine(command, out) == AssuanSession::Action::Prompt) {
      break;
    }
  }
  if (!session.waiting()) {
    std::fprintf(stderr, "noctalia-askpass: malformed prompt\n");
    return 1;
  }

  auto request = session.request();
  request.offerSave = key.has_value() && keyring.enabled();
  auto answer = secret_prompt::askPlugin(request, -1);
  int status = answer.status == BridgeStatus::Ok ? 0 : 1;
  switch (plan.mode) {
  case AskpassMode::Secret:
    if (status == 0) {
      if (!printSecret(answer.value)) {
        status = 1;
      } else if (answer.save && secret_prompt::unlocksKey(*key, answer.value)) {
        // ssh waits for us to exit. A wrong passphrase is not saved; ssh asks again.
        keyring.store(secret_prompt::sshKeyringItem(key->path), answer.value);
      }
    }
    break;
  case AskpassMode::Confirm:
    break;
  case AskpassMode::Info:
    // ssh kills the notice once the key was used; that is not a failure.
    if (answer.status == BridgeStatus::Aborted) {
      status = 0;
    }
    break;
  }
  secret_prompt::wipe(answer.value);
  return status;
}
