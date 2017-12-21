function run_test() {
  var sb = new Cu.Sandbox('http://www.example.com',
                          { wantGlobalProperties: ["CSS"] });
  sb.do_check_eq = do_check_eq;
  Cu.evalInSandbox('Assert.equal(CSS.escape("$"), "\\\\$");',
                   sb);
  Cu.importGlobalProperties(["CSS"]);
  Assert.equal(CSS.escape("$"), "\\$");
}
