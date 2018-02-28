function run_test() {
  var sb = Cu.Sandbox(this, {wantComponents: false});

  var rv = Cu.evalInSandbox("this.Components", sb);
  do_check_eq(rv, undefined);
}  
