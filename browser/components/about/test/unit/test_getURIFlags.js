ChromeUtils.import("resource://gre/modules/Services.jsm");

const contract = "@mozilla.org/network/protocol/about;1?what=newtab";
const am = Cc[contract].getService(Ci.nsIAboutModule);
const uri = Services.io.newURI("about:newtab");

function run_test() {
  test_AS_disabled_flags();
}

// Since tiles isn't e10s capable, it shouldn't advertise that it can load in
// the child.
function test_AS_disabled_flags() {
  let flags = am.getURIFlags(uri);

  ok(!(flags & Ci.nsIAboutModule.URI_MUST_LOAD_IN_CHILD));
}
