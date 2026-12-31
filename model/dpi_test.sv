// Checks that SystemVerilog can call the model and gets the lanes in the right order.
module dpi_test;
  import model_pkg::*;

  int launch[32];
  int result[36];
  int expected;

  initial begin
    model_reset();
    if (model_read_reg('h000) != 'h47505531) $fatal(1, "wrong ID");
    model_write_mem('h100, 'h12345678);
    if (model_read_mem('h100) != 'h12345678) $fatal(1, "wrong memory data");

    // MUL r0, r0, r0 with 1.5 x -2
    if (model_alu('h20000000, 'h00018000, -'h20000, 0) != -'h30000) $fatal(1, "wrong product");

    model_write_reg('h080, 'h00020000);  // c0 = 2.0
    model_write_reg('h404, 'h30001801);  // MAD r0, r1, c0, r1
    model_write_reg('h408, 'hE0803080);  // OUT.0.end r0, r2, r3
    foreach (launch[i]) launch[i] = i;
    model_run_shader(1, 1, 'hF, 0, 0, launch, result);
    for (int lane = 0; lane < 4; lane++) begin
      expected = 3 * (4 + lane);
      if (result[lane] != expected) $fatal(1, "lane %0d is %0d", lane, result[lane]);
      if (result[4 + lane] != 8 + lane) $fatal(1, "wrong second value");
      if (result[8 + lane] != 12 + lane) $fatal(1, "wrong third value");
    end
    $display("model from SystemVerilog: PASS");
    $finish;
  end
endmodule
