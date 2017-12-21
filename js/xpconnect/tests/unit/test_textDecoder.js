function run_test() {
  sb = new Cu.Sandbox('http://www.example.com',
                      { wantGlobalProperties: ["TextDecoder", "TextEncoder"] });
  sb.do_check_eq = do_check_eq;
  Cu.evalInSandbox('Assert.equal(new TextDecoder().encoding, "utf-8");' +
                   'Assert.equal(new TextEncoder().encoding, "utf-8");',
                   sb);
  Cu.importGlobalProperties(["TextDecoder", "TextEncoder"]);
  Assert.equal(new TextDecoder().encoding, "utf-8");
  Assert.equal(new TextEncoder().encoding, "utf-8");
}
