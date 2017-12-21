function run_test() {
  sb = new Cu.Sandbox('http://www.example.com',
                      { wantGlobalProperties: ["atob", "btoa"] });
  sb.do_check_eq = do_check_eq;
  Cu.evalInSandbox('var dummy = "Dummy test.";' +
                   'Assert.equal(dummy, atob(btoa(dummy)));' +
                   'Assert.equal(btoa("budapest"), "YnVkYXBlc3Q=");',
                   sb);
}
