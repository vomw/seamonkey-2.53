function run_test() {
  try {
    var sts = Cc["@mozilla.org/network/socket-transport-service;1"]
                .getService(Ci.nsISocketTransportService);
  } catch(e) {}

  do_check_true(!!sts);
}
