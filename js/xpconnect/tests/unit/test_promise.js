function run_test() {
  sb = new Cu.Sandbox('http://www.example.com');
  sb.do_check_eq = do_check_eq;
  Cu.evalInSandbox('do_check_eq(typeof new Promise(function(resolve){resolve();}), "object");',
                   sb);
  Assert.equal(typeof new Promise(function(resolve){resolve();}), "object");
}
