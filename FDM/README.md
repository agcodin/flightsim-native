# JSBSim flight model files

These files come from JSBSim's repository, and some of them came there from FlightGear. We treat
every file here as GPL, version 2 or later, and `COPYING` holds that licence's text.

- `aircraft/737/737.xml` says GPL in its own header.
- `aircraft/777-300ER/777-300ER.xml` is our 777-300ER, changed from JSBSim's 787-8. That model
  came from FlightGear's FGAddon, where aircraft are GPL.
- `aircraft/A320/A320.xml` and `aircraft/c172p/c172p.xml` carry no licence tag. JSBSim's
  repository is LGPL-2.1, and FlightGear's versions of these aircraft are GPL, so the stricter one
  applies here.
- `engine/GE90-115B.xml` is ours, written in the same format as JSBSim's turbine engines.
- The other engine files are JSBSim's own and unchanged.

Every line we changed in an upstream file has a comment that mentions FlightSim, apart from the
777-300ER, which says in its header that it is derived from the 787-8. Running
`diff ThirdParty/jsbsim/aircraft/737/737.xml FDM/aircraft/737/737.xml` shows the changes to the 737,
and the same works for the others.

The game reads these files at run time as data. They aren't compiled or linked into it, and they
ship as plain text alongside it, with this note and the licence.
