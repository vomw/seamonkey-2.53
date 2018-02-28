function run_test() {
  var sp = Cc["@mozilla.org/systemprincipal;1"].
           createInstance(Ci.nsIPrincipal);
  var s = Cu.Sandbox(sp);
  s.a = [];
  s.Cu = Components.utils;
  s.C = Components;
  s.do_check_neq = do_check_neq;
  Cu.evalInSandbox("do_check_neq(Cu.import, undefined);", s);
}
