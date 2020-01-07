etc.


devtools
--------

The `Firefox Developer Tools <https://developer.mozilla.org/docs/Tools>`__ server and client components.


docs
----

Contains the documentation configuration (`Sphinx <http://www.sphinx-doc.org/>`__ based), the index page
and the contribution pages.


docshell
--------

Implementation of the docshell, the main object managing things related
to a document window. Each frame has its own docshell. It contains
methods for loading URIs, managing URI content listeners, etc. It is the
outermost layer of the embedding API used to embed a Gecko browser into
an application.
