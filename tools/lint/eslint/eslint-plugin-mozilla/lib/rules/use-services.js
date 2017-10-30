--- use-services.js
+++ use-services.js
@@ -19,18 +19,18 @@ const path = require("path");
  * file.
  */
 var servicesASTParser = {
   identifiers: {},
   // These interfaces are difficult/not possible to get via processing.
   result: {
     "nsIPrefBranch": "prefs",
     "nsIPrefService": "prefs",
-    "nsIXULRuntime": "appInfo",
-    "nsIXULAppInfo": "appInfo",
+    "nsIXULRuntime": "appinfo",
+    "nsIXULAppInfo": "appinfo",
     "nsIDirectoryService": "dirsvc",
     "nsIProperties": "dirsvc",
     "nsIFrameScriptLoader": "mm",
     "nsIProcessScriptLoader": "ppmm",
     "nsIIOService": "io",
     "nsIIOService2": "io",
     "nsISpeculativeConnect": "io",
     "nsICookieManager": "cookies"
