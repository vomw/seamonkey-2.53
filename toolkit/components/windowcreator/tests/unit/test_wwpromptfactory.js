function run_test() {
  // Make sure that getting both nsIAuthPrompt and nsIAuthPrompt2 works
  // (these should work independently of whether the application has
  // nsIPromptService2)
  var ww = Cc["@mozilla.org/embedcomp/window-watcher;1"]
             .getService();

  var prompt;

  prompt = ww.nsIWindowWatcher.getNewPrompter(null);
  do_check_neq(prompt, null);
  prompt = ww.nsIWindowWatcher.getNewAuthPrompter(null);
  do_check_neq(prompt, null);

  prompt = ww.nsIPromptFactory.getPrompt(null,
                                         Ci.nsIPrompt);
  do_check_neq(prompt, null);
  prompt = ww.nsIPromptFactory.getPrompt(null,
                                         Ci.nsIAuthPrompt);
  do_check_neq(prompt, null);
  prompt = ww.nsIPromptFactory.getPrompt(null,
                                         Ci.nsIAuthPrompt2);
  do_check_neq(prompt, null);
}
