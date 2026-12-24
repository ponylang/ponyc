## Fix `pony-agent-server` leaving out private implementors in the trait's own package

The `implementors` query left out every private type, even those in the same package as the trait or interface. Now it lists those. It still leaves out the private types of other packages.

It also listed the types of object literals and lambdas in other packages, with names such as `$2$0`. Now it lists those only if they are in the same package as the trait or interface.
