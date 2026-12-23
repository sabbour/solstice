FROM pytorch/pytorch:2.5.1-cuda12.4-cudnn9-runtime
RUN pip install --no-cache-dir azure-identity==1.19.0 azure-storage-blob==12.24.0 \
    onnx==1.17.0 onnxruntime==1.20.1 numpy==2.1.3
WORKDIR /work
COPY runner.py /opt/prism/runner.py
ENTRYPOINT ["python", "-u", "/opt/prism/runner.py"]
