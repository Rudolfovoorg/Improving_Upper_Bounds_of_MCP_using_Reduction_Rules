# mosek_comp_lovasz

Build:

```sh
make
```

The `Makefile` uses `/opt/mosek/11.1` by default. Override it with
`MOSEK_HOME`, `MSKHOME`, `MOSEK_INCLUDE`, or `MOSEK_LIBDIR` if needed.

Usage:

```sh
./mosek_comp_lovasz <number_of_cores> <graph_file>
```

The program accepts DIMACS edge files (`p edge n m`, `e u v`), simple edge
lists with an optional `n m` or `n` header, and square `0/1` adjacency
matrices. DIMACS labels are treated as 1-based. For plain edge lists, labels
are treated as 0-based if a vertex `0` appears, and 1-based otherwise.

If a file named `mosek.lic` is placed in the same directory as the
`mosek_comp_lovasz` executable, the program passes that path to MOSEK before
the first optimization. If no colocated license is present, MOSEK uses its
normal license search rules.

This binary was used to manually test which number of cores is most suitable for computation of certain graphs.