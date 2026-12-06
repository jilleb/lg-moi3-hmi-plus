import jdk.internal.org.objectweb.asm.ClassReader;
import jdk.internal.org.objectweb.asm.ClassWriter;
import jdk.internal.org.objectweb.asm.Opcodes;
import jdk.internal.org.objectweb.asm.tree.AbstractInsnNode;
import jdk.internal.org.objectweb.asm.tree.ClassNode;
import jdk.internal.org.objectweb.asm.tree.MethodInsnNode;
import jdk.internal.org.objectweb.asm.tree.MethodNode;

import java.nio.file.Files;
import java.nio.file.Paths;

/**
 * Makes tile-runtime's HmiPlusSettings.kinds() return MenuFilter.top(rows):
 * one call inserted before every areturn of kinds().
 *
 * Usage: PatchMenu IN.class OUT.class
 */
public final class PatchMenu {
    private static final String OWNER = "moi3/performance/HmiPlusSettings";
    private static final String FILTER = "moi3/performance/MenuFilter";

    public static void main(String[] args) throws Exception {
        ClassNode node = new ClassNode();
        new ClassReader(Files.readAllBytes(Paths.get(args[0]))).accept(node, 0);
        if (!OWNER.equals(node.name)) {
            throw new IllegalStateException("Unexpected class " + node.name);
        }
        int patched = 0;
        for (MethodNode method : node.methods) {
            if (!"kinds".equals(method.name) || !"()[I".equals(method.desc)) {
                continue;
            }
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn instanceof MethodInsnNode && FILTER.equals(((MethodInsnNode) insn).owner)) {
                    throw new IllegalStateException("Already patched");
                }
            }
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn.getOpcode() == Opcodes.ARETURN) {
                    method.instructions.insertBefore(insn,
                            new MethodInsnNode(Opcodes.INVOKESTATIC, FILTER, "top", "([I)[I", false));
                    patched++;
                }
            }
        }
        if (patched == 0) {
            throw new IllegalStateException("HmiPlusSettings.kinds() return not found");
        }
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        Files.write(Paths.get(args[1]), writer.toByteArray());
        System.out.println("Patched " + OWNER + ".kinds() (" + patched + " returns)");
    }
}
