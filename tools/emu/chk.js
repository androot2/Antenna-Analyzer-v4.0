var src = new java.lang.String(java.nio.file.Files.readAllBytes(java.nio.file.Paths.get("page.js")), "UTF-8");
try { new Function(String(src)); print("JS syntax OK"); } catch (e) { print("SYNTAX ERROR: " + e); }
