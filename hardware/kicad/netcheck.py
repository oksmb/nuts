"""Read a KiCad netlist (kicadsexpr) into {net name: {(ref, pin), ...}}."""
from kischgen import find, first, parse


def read_netlist(path):
    tree = parse(open(path, encoding="utf-8").read())
    nets = {}
    nets_node = first(tree, "nets")
    if nets_node:
        for net in find(nets_node, "net"):
            name_node = first(net, "name")
            if not name_node:
                continue
            nodes = set()
            for node in find(net, "node"):
                r = first(node, "ref")
                p = first(node, "pin")
                if r and p:
                    nodes.add((str(r[1]), str(p[1])))
            nets[str(name_node[1])] = nodes
    comps = {}
    comps_node = first(tree, "components")
    if comps_node:
        for comp in find(comps_node, "comp"):
            r = first(comp, "ref")
            v = first(comp, "value")
            fp = first(comp, "footprint")
            if r and v:
                comps[str(r[1])] = (str(v[1]), str(fp[1]) if fp and len(fp) > 1 else "")
    return nets, comps
